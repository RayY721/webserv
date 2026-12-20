# Configs for the evaluation

One config per check of the evaluation sheet. Run everything from the root of the
repo: the paths in these files are relative to the folder webserv is started from.
`tests/test_eval_configs.py` checks that each config still shows what it is made for.

| Check | Start | Try | Expected |
| --- | --- | --- | --- |
| Several ports, different sites | `./webserv conf/eval/ports.conf` | `curl localhost:8080`<br>`curl localhost:8081`<br>`curl localhost:8082` and `:8083`<br>`curl localhost:8090` and `curl $(ipconfig getifaddr en0):8090`<br>`curl $(ipconfig getifaddr en0):8080` | Site A<br>Site B<br>the same listing of `www/` (one server, two ports)<br>Site B on both: 8090 listens on every interface (`0.0.0.0`)<br>connection refused: 8080 listens only on `127.0.0.1` |
| Same port twice | `./webserv conf/eval/duplicate_port.conf` | | `line 11: 127.0.0.1:8080 conflicts with 127.0.0.1:8080 on line 6`, exit 1 |
| Two servers at once, common port | `./webserv conf/eval/ports.conf` in two terminals | | the second one prints a bind error for 8080 and exits 1: a port can belong to only one process |
| Custom error page | `./webserv conf/eval/error_page.conf` | `curl -i localhost:8080/missing`<br>`curl -i localhost:8081/missing` | 404 with `www/errors/404.html`<br>404 with the built-in page |
| Body limit (20 bytes) | `./webserv conf/eval/body_limit.conf` | `curl -i -X POST -H "Content-Type: plain/text" --data "BODY IS HERE" localhost:8080/cgi-bin/test.py`<br>same with `--data "BODY IS HERE write something longer"` | 200, the body echoed back<br>413 |
| Routes to folders | `./webserv conf/eval/routes.conf` | `curl localhost:8080/a/`<br>`curl localhost:8080/b/`<br>`curl localhost:8080/list/`<br>`curl -i localhost:8080/old` | Site A<br>Site B<br>listing of `www/`<br>301 to `/a/` |
| Default file of a folder | `./webserv conf/eval/routes.conf` | `curl -i localhost:8080/empty/` | 200, `www/site-a/empty.html` (empty) |
| Allowed methods | `./webserv conf/eval/methods.conf` | `echo hi > www/uploads/a.txt`<br>`curl -i -X DELETE localhost:8080/readonly/a.txt`<br>`curl -i -X DELETE localhost:8080/uploads/a.txt` | <br>405 with `Allow: GET`, file still there<br>204, file gone |
| Unknown method | `./webserv conf/eval/methods.conf` | `curl -i -X FOO localhost:8080/`<br>`curl -i localhost:8080/` | 405<br>200: the server is still running |
| Uploads (limit 10 MB) | `./webserv conf/eval/uploads.conf` | `curl -i -F "file=@www/site-a/image.png" localhost:8080/uploads/`<br>`curl localhost:8080/uploads/`<br>`curl -s localhost:8080/uploads/image.png \| cmp - www/site-a/image.png`<br>`curl -i -X DELETE localhost:8080/uploads/image.png` | 201<br>listing with `image.png`<br>no output: the same bytes came back<br>204 |
| CGI with GET, script without Content-Length | `./webserv conf/eval/cgi.conf` | `curl -i localhost:8080/cgi-bin/hello.py` | 200, a small HTML page with `Method: GET`; the script sends no Content-Length; the server reads to EOF and adds one |
| CGI with arguments | `./webserv conf/eval/cgi.conf` | `curl "localhost:8080/cgi-bin/query.py?name=lucho"` | `Hello, lucho` |
| CGI environment | `./webserv conf/eval/cgi.conf` | `curl -H "X-Demo: yes" localhost:8080/cgi-bin/env.py` | the CGI variables and the headers, one per line, with `HTTP_X_DEMO=yes` |
| CGI with POST, also chunked | `./webserv conf/eval/cgi.conf` | `curl --data "hello" localhost:8080/cgi-bin/echo.py`<br>`curl -H "Transfer-Encoding: chunked" --data "hello" localhost:8080/cgi-bin/echo.py` | `method: POST`, `length: 5`, `body: hello`<br>the same: the server un-chunked the body |
| CGI runs in its folder | `./webserv conf/eval/cgi.conf` | `curl localhost:8080/cgi-bin/relative.py` | `read from the script folder` (`cgi-bin/relative.txt`, opened with a relative path) |
| CGI chooses the status | `./webserv conf/eval/cgi.conf` | `curl -i localhost:8080/cgi-bin/status.py` | `201 Created` |
| CGI with an error | `./webserv conf/eval/cgi.conf` | `curl -i localhost:8080/cgi-bin/error.py` | 502 with our error page; the traceback stays in the server's terminal |
| CGI with an infinite loop | `./webserv conf/eval/cgi.conf` | `curl -i localhost:8080/cgi-bin/loop.py`<br>meanwhile, in a second terminal: `curl localhost:8080/` | 504 after about 30 s<br>Site A at once: the server keeps answering |
| CGI in a browser | `./webserv conf/eval/cgi.conf` | open http://127.0.0.1:8080/cgi.html | a link to each script above and a form that POSTs to `echo.py`; its answer is URL-encoded, e.g. `message=hello+world`: echo.py sends the body back exactly as the browser sent it |

The browser check uses `conf/default.conf` (`./webserv`, then open http://127.0.0.1:8080).
The stress test with siege is in `tests/README.md`, section 9.

## The 42 testers (`tester` and `cgi_tester`)

Optional programs that come with the subject. `tester` sends the requests and
stops at the first error; `cgi_tester` is the CGI program our server runs for `.bla`
files. They only run on x86-64 Linux (`uname -m` shows `x86_64`).

**1. Set up.** Put both programs in `/tmp/eval42` (not in the repo), then run:

```bash
cd /tmp/eval42 && chmod +x tester cgi_tester
mkdir -p YoupiBanane/nop YoupiBanane/Yeah
for f in youpi.bad_extension youpi.bla youpla.bla nop/youpi.bad_extension nop/other.pouic Yeah/not_happy.bad_extension; do echo "$f" > YoupiBanane/$f; done
cat > tester.conf <<'EOF'
server {
    listen 127.0.0.1:8080;
    root www/site-a;
    client_max_body_size 100000000;

    location / {
        methods GET;
    }
    location /directory {
        methods GET POST;
        root /tmp/eval42/YoupiBanane;
        index youpi.bad_extension;
        cgi .bla /tmp/eval42/cgi_tester;
    }
    # Workaround 1: a root that does not exist, so this gives 404.
    location /directory/Yeah {
        root /tmp/eval42/none;
    }
    # The location above hides the whole folder, but the tester wants this file.
    location /directory/Yeah/not_happy.bad_extension {
        root /tmp/eval42/YoupiBanane/Yeah/not_happy.bad_extension;
    }
    # Workaround 3: the root is a script, so the CGI answers every POST.
    location /post_body {
        methods POST;
        client_max_body_size 100;
        root /tmp/eval42/YoupiBanane/youpi.bla;
        cgi .bla /tmp/eval42/cgi_tester;
    }
}
EOF
cd -
```

The tester prints its own instructions, but following them exactly is not enough.
The block above adds three things:

1. **404 for `/directory/Yeah`.** The instructions don't say which answer they expect.
   The folder has no index file and its listing is off, so we would send 403, like
   NGINX. The tester wants 404: two extra locations in the config give it that.
2. **The file `youpla.bla`.** The instructions don't mention it, but the tester sends
   it a POST and wants 200.
3. **An answer for `/post_body`.** The instructions only say it "must answer anything to
   POST request". We let the CGI answer.

**2. Run**, from the root of the repo, in two terminals:

```bash
./webserv /tmp/eval42/tester.conf
/tmp/eval42/tester http://localhost:8080
```

Press Enter at each `press enter to continue`. It passes if it ends without
`FATAL ERROR ON LAST TEST` and `echo $?` shows 0. The last test sends 20 bodies of
100 MB at once: webserv used about 4 GB of memory.

## Not covered: hostnames

The sheet also asks for several servers with different hostnames
(`curl --resolve example.com:8080:127.0.0.1 http://example.com:8080/`). Virtual
hosts are not in the mandatory part of the subject and we have no `server_name`:
each listening socket belongs to exactly one server (see `docs/config.md`, A).
