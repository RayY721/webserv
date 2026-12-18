*This project has been created as part of the 42 curriculum by dachin, kuyu, luimarti.*

# webserv

## Description

webserv is an HTTP/1.1 server written in C++. The goal of the project is to understand how the web works from the inside: what a browser sends, what a server answers, and how one program can serve many clients at the same time without ever blocking.

The server reads a configuration file in the style of NGINX and then:

- listens on several `host:port` pairs, each with its own server block;
- handles every client in a single `poll()` loop with non-blocking sockets;
- answers GET, POST and DELETE;
- serves static files with their Content-Type, a folder's default index file, or a directory listing (`autoindex`);
- sends redirects (`return`), custom error pages (`error_page`) and 405 for a method a route doesn't accept;
- refuses bodies over `client_max_body_size`, and reads chunked bodies;
- saves uploaded files, from a browser form (`multipart/form-data`) or from a raw body, in a route's `upload_store`;
- runs CGI scripts by file extension (for example Python), gives 502 for a script that fails and 504 for one still running after 30 s.

The work was split in three parts:

- **Network:** sockets, the `poll()` loop, reading requests, sending responses, running CGI processes.
- **HTTP:** the request parser, routing, static files, error pages, directory listings, redirects, methods, DELETE, body limits, uploads, and sending requests to the CGI.
- **Configuration and CGI:** the configuration parser, the CGI environment and the CGI output.

## Instructions

**Requirements:** Linux or macOS, a C++ compiler (`c++`) and `make`. Python 3 is needed for the CGI scripts and the tests; `siege` is optional, for the stress test.

**Build:**

```sh
make            # builds ./webserv
make clean      # removes the object files
make fclean     # removes the object files and ./webserv
make re         # fclean, then make
```

**Run** from the root of the repository, because the paths in the configuration files are relative to the folder webserv is started from:

```sh
./webserv conf/default.conf
```

Then open http://127.0.0.1:8080 and http://127.0.0.1:8081 in a browser. `conf/default.conf` has two servers: on 8080, a static site, a `/uploads` route (upload, list, download, delete), a `/cgi-bin` route for Python scripts and a redirect on `/old`; on 8081, a second site. The configuration syntax and its defaults are in `docs/config.md`.

**Evaluation:** `conf/eval/` has one configuration for each check of the evaluation sheet. `conf/eval/README.md` gives the command to start each one, the `curl` commands to type and the expected result.

**Tests:**

```sh
make && python3 tests/run_all.py
```

`tests/README.md` explains how the tests work and how to run the stress test with `siege`.

## Resources

**References**

- [RFC 9110, HTTP Semantics](https://www.rfc-editor.org/rfc/rfc9110): methods, status codes, headers.
- [RFC 9112, HTTP/1.1](https://www.rfc-editor.org/rfc/rfc9112): message format, Content-Length and chunked bodies.
- [RFC 3875, The Common Gateway Interface](https://www.rfc-editor.org/rfc/rfc3875): CGI environment variables and output.
- [RFC 7578, multipart/form-data](https://www.rfc-editor.org/rfc/rfc7578) and [RFC 2046, section 5.1](https://www.rfc-editor.org/rfc/rfc2046#section-5.1): the format of browser form uploads.
- [NGINX documentation](https://nginx.org/en/docs/), especially [ngx_http_core_module](https://nginx.org/en/docs/http/ngx_http_core_module.html): our reference for behaviour. When the subject didn't decide a case, we ran a local NGINX and compared its answers with ours.
- [MDN, HTTP](https://developer.mozilla.org/en-US/docs/Web/HTTP): an introduction to requests, responses and status codes.
- [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/) and `man 2 poll`: sockets and `poll()`.

**How AI was used**

We used AI in all three parts:

- to explain topics that were new to us (HTTP, sockets, multipart bodies, C++ features) before each issue;
- to plan each issue step by step, and to suggest code that we applied, tested and can explain line by line;
- for read-only code reviews before opening each pull request, which found bugs that were then fixed and covered by tests;
- to check behaviour against a local NGINX, and to draft issues, pull request descriptions and test cases.

Every change was reviewed by the team in a pull request before it was merged.
