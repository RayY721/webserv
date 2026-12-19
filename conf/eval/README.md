# Configs for the evaluation

One config per check of the evaluation sheet. Run everything from the root of the
repo: the paths in these files are relative to the folder webserv is started from.
`tests/test_eval_configs.py` checks that each config still shows what it is made for.

| Check | Start | Try | Expected |
| --- | --- | --- | --- |
| Several ports, different sites | `./webserv conf/eval/ports.conf` | `curl localhost:8080`<br>`curl localhost:8081`<br>`curl localhost:8082` and `:8083` | Site A<br>Site B<br>the same listing of `www/` (one server, two ports) |
| Same port twice | `./webserv conf/eval/duplicate_port.conf` | | `line 11: 127.0.0.1:8080 conflicts with 127.0.0.1:8080 on line 6`, exit 1 |
| Two servers at once, common port | `./webserv conf/eval/ports.conf` in two terminals | | the second one prints a bind error for 8080 and exits 1: a port can belong to only one process |
| Custom error page | `./webserv conf/eval/error_page.conf` | `curl -i localhost:8080/missing`<br>`curl -i localhost:8081/missing` | 404 with `www/errors/404.html`<br>404 with the built-in page |
| Body limit (20 bytes) | `./webserv conf/eval/body_limit.conf` | `curl -i -X POST -H "Content-Type: plain/text" --data "BODY IS HERE" localhost:8080/cgi-bin/test.py`<br>same with `--data "BODY IS HERE write something longer"` | 200, the body echoed back<br>413 |
| Routes to folders | `./webserv conf/eval/routes.conf` | `curl localhost:8080/a/`<br>`curl localhost:8080/b/`<br>`curl localhost:8080/list/`<br>`curl -i localhost:8080/old` | Site A<br>Site B<br>listing of `www/`<br>301 to `/a/` |
| Default file of a folder | `./webserv conf/eval/routes.conf` | `curl -i localhost:8080/empty/` | 200, `www/site-a/empty.html` (empty) |
| Allowed methods | `./webserv conf/eval/methods.conf` | `echo hi > www/uploads/a.txt`<br>`curl -i -X DELETE localhost:8080/readonly/a.txt`<br>`curl -i -X DELETE localhost:8080/uploads/a.txt` | <br>405 with `Allow: GET`, file still there<br>204, file gone |
| Unknown method | `./webserv conf/eval/methods.conf` | `curl -i -X FOO localhost:8080/`<br>`curl -i localhost:8080/` | 405<br>200: the server is still running |
| Uploads (limit 10 MB) | `./webserv conf/eval/uploads.conf` | `curl -i -F "file=@www/site-a/image.png" localhost:8080/uploads/`<br>`curl localhost:8080/uploads/`<br>`curl -s localhost:8080/uploads/image.png \| cmp - www/site-a/image.png`<br>`curl -i -X DELETE localhost:8080/uploads/image.png` | 201<br>listing with `image.png`<br>no output: the same bytes came back<br>204 |
| CGI | `./webserv conf/eval/cgi.conf` | `curl localhost:8080/cgi-bin/test.py`<br>`curl --data "hello" localhost:8080/cgi-bin/test.py`<br>`curl -H "Transfer-Encoding: chunked" --data "hello" localhost:8080/cgi-bin/test.py`<br>`curl "localhost:8080/cgi-bin/test.py?env"` | `method: GET`<br>`method: POST`, body echoed<br>same, the chunks decoded<br>the CGI environment |

The browser check uses `conf/default.conf` (`./webserv`, then open http://127.0.0.1:8080).
The stress test with siege is in `tests/README.md`, section 9.

## Not covered: hostnames

The sheet also asks for several servers with different hostnames
(`curl --resolve example.com:8080:127.0.0.1 http://example.com:8080/`). Virtual
hosts are not in the mandatory part of the subject and we have no `server_name`:
each listening socket belongs to exactly one server (see `docs/config.md`, A).
