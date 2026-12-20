# Webserv configuration contract

This is the configuration contract for issue #9. It describes the syntax used
by `conf/default.conf` so that the listening-socket code (A), HTTP/route code
(B), and config/CGI code (C) implement one contract. **Decisions** below are
final: A's and B's PR answers are adopted as given, and C's proposals are
adopted as written. Items still needing a decision are listed under
**Still open**. The server, parser, sample
website, and CGI program are not ready, so this draft is not intended to run
or be tested yet.

## File shape

```text
server {
    listen 127.0.0.1:8080;
    root www/site-a;

    location /uploads {
        methods GET POST DELETE;
        upload_store www/uploads;
    }
}
```

Proposed grammar: a file contains one or more `server { ... }` blocks. A
`server` contains directives and zero or more `location <URL-prefix> { ... }`
blocks. A directive ends with `;`. Braces and semicolons are separate tokens;
spaces and newlines separate words. `#` starts a comment that ends at the next
newline. The sample uses simple paths without spaces or quoting. Relative
filesystem paths are relative to the folder webserv is started from (the
repo root), as specified below.

The program may receive a config path as `./webserv <path>`. C proposes
`conf/default.conf` when no argument is supplied (see question 15).

## Directives

The table gives the decided syntax, meaning, and defaults.
`server` means the rule applies to that server block; `location` means it applies to matching requests.
The table is a quick reference; the detailed rules and remaining decisions are recorded below.

| Directive | Scope and syntax | Intended meaning | Default | Example |
| --- | --- | --- | --- | --- |
| `listen` | `server`: `listen <IPv4-address-or-localhost>:<port>;` or `listen <port>;` | Open an IPv4 listener; a bare port means `0.0.0.0:<port>`. A server may have several nonconflicting listeners. | Required in every server; no default listener. | `listen 127.0.0.1:8080;` |
| `root` | `server` or `location`: `root <directory>;` | Directory from which static URL paths are resolved. A location value overrides the server value. | Server: `.` (the folder webserv is started from). Location: inherit server root. | `root www/site-a;` |
| `index` | `server` or `location`: `index <filename>;` | File to try when the mapped URL is a directory. | Server: `index.html`. Location: inherit server index. | `index index.html;` |
| `error_page` | `server`: `error_page <status> <file>;` | Custom response file for that HTTP error status; otherwise use a built-in page. May repeat for different statuses. | Unset: use the built-in error page for that status. | `error_page 404 www/errors/404.html;` |
| `client_max_body_size` | `server` or `location`: `client_max_body_size <size>;` | Reject a request body larger than this many bytes. `<size>` is a byte count, optionally followed by `k`/`K` (×1024) or `m`/`M` (×1048576), as in NGINX. | Server: 1048576 bytes (1 MiB). Location: inherit the server's value. | `client_max_body_size 1048576;` |
| `methods` | `location`: `methods <method>...;` | Allow the listed methods on this route. Only uppercase `GET`, `POST`, `DELETE` are valid; anything else is a config error. At minimum, the project must support GET, POST and DELETE somewhere. | `GET` only. | `methods GET POST DELETE;` |
| `autoindex` | `location`: `autoindex on\|off;` | Enable or disable a directory listing when no index file applies. | `off`. | `autoindex off;` |
| `return` | `location`: `return <3xx-status> <target>;` | Redirect requests matching this route. | Unset: no redirect. | `return 301 /new;` |
| `upload_store` | `location`: `upload_store <directory>;` | Permit uploads on this route and save files in this directory. | Unset: uploads disabled. | `upload_store www/uploads;` |
| `cgi` | `location`: `cgi <extension> <executable>;` | Run matching script files through the named CGI executable. | Unset: CGI disabled. | `cgi .py /usr/bin/python3;` |

`conf/default.conf` is an illustrative proposal. It shows all ten directives,
two listening ports, static files, a redirect, an upload route, and one CGI
type. Its paths are placeholders for discussing the intended format; they do
not imply that the files or directories exist yet.

## Decisions

A's and B's written answers are adopted as given; C's proposals are adopted as
written. They describe intended behavior, not tested implementation.

### A — listeners (questions 1–3)

- `listen` accepts a dotted IPv4 address or `localhost` plus a port, or a bare
  port meaning `0.0.0.0:<port>`. `0.0.0.0` means every IPv4 interface. No IPv6
  is planned. C validates each listen value: a dotted IPv4 address or
  `localhost` with a port, or a bare port. Ports must contain decimal digits
  only and be in 1–65535; reject invalid values and overflow before narrowing
  to `unsigned short`. C stores host and port; A resolves them with
  `getaddrinfo` using `AF_INET` and `AI_PASSIVE`.
- Every server must contain at least one explicit `listen`. C rejects a
  missing listener with `webserv: <path>: line N: server block has no listen directive`,
  using the server block opening line. There is no fallback listener.
- A server may have multiple listeners. A resolved address/port collision
  anywhere in the file is a config error; a wildcard listener conflicts with
  any listener on the same port. Each listening socket belongs to exactly one
  server, selected by listening fd rather than the HTTP `Host` header.
  **A owns this check in A8**, after resolving all configured addresses and
  before any `bind()`. For example, `localhost:8080` and `127.0.0.1:8080`
  conflict when localhost resolves to that address. C owns syntax and
  structural validation, not resolved endpoint collision detection.
- If any bind fails, startup fails with a useful host/port error, closes
  sockets already opened, and exits non-zero. The server must not run with
  only some configured listeners.

### B — routes and responses (questions 4–10)

- `location` matches a URI path prefix at a segment boundary: `/images`
  matches `/images` and `/images/a.png`, but not `/images-old/a.png`. The
  longest matching location wins.
- **Decided in #26 (B and C):** the parser stores a location path without a
  trailing `/`, except `/` itself: `location /uploads/` and
  `location /uploads` both become `/uploads`. Route code therefore handles
  one form only.
- **Decided in #26 (B and C):** if a server has no `location /`, the parser
  adds one with no directives of its own: it uses the server's `root` and
  `index`, allows GET only, and has autoindex off. Every URI then matches at
  least one location, and route code needs no "no location matched" case.
- **Decided in #26 (B and C):** the parser converts `methods` words to the
  shared `Method` enum (`include/Method.hpp`, also used by `Request`).
  Method names are uppercase `GET`, `POST`, and `DELETE` only; any other word
  (`get`, `GETT`, `PUT`) is a config error with its line number. The 405 check
  compares the request's `Method` directly with the location's set.
- Remove the matching location prefix before joining the remainder to its
  `root`: `/images/a.png` with `root ../www/img` maps to `../www/img/a.png`.
  Joining must produce exactly one separator. This `root` behavior resembles
  NGINX `alias` rather than NGINX `root`.
- Only `root`, `index` and `client_max_body_size` may appear at both server and
  location levels; a location value overrides the inherited server value, so it
  can be smaller or bigger. `listen` and `error_page` are server-only.
  `methods`, `autoindex`, `return`, `upload_store`, and `cgi` are location-only.
- Absent `methods` means GET only; absent `autoindex` means off. A disallowed
  method gets 405 with an `Allow` header listing permitted methods.
- `return` takes precedence over file serving, uploads, and CGI. Supported
  redirect codes are 301, 302, 303, 307, and 308; other codes are a config
  error. The target is copied to `Location` as a path or full URL. The 405 for
  a disallowed method comes first (B11, like NGINX's `limit_except`), so a
  redirect only applies to the methods in `methods` (GET by default): a 307 or
  308 meant for a POST needs `methods GET POST`.
- Uploads require both `upload_store` and POST in `methods`; POST creates a
  file and returns 201. The filename is the form's filename, or the final URI
  segment for a raw body (`POST /uploads/notes.txt` -> `notes.txt`); a raw body
  with nothing after the location's prefix (`POST /uploads`) gets 400. Any
  directory part is removed (`../../etc/passwd` -> `passwd`) so nothing is
  written outside `upload_store`. An existing file with that name is replaced.
  GET downloads and DELETE deletes as on any route; PUT gets 405.
  A name whose extension has `cgi` in the same location, in any case (`.PY`
  too), gets 403, so an upload can't be run later. A POST to a script that
  already exists (or to a folder whose index file is one) runs it as CGI
  instead. The 403 only looks at the upload's own location: don't point
  `upload_store` into a folder that another location runs as CGI, or uploaded
  scripts could run there.
- A request runs as CGI when its script extension matches `cgi` in the
  selected location and its method is GET or POST and permitted by `methods`.
  Other files are served normally to GET; a POST to them gets 405, like NGINX
  (B18). DELETE does not run CGI. The CGI working directory is the script's
  own directory.
- **Decided (C8):** the CGI child `chdir`s into the script's folder and gets
  the script's basename as its argument. Its environment (`include/CgiEnv.hpp`)
  has `GATEWAY_INTERFACE`, `SERVER_PROTOCOL`, `SERVER_PORT`,
  `SERVER_SOFTWARE`, `SERVER_NAME` (the `Host` header without its port),
  `REQUEST_METHOD`, `QUERY_STRING`, `CONTENT_LENGTH`, `CONTENT_TYPE`,
  `REQUEST_URI`, `SCRIPT_FILENAME`, `SCRIPT_NAME`, `PATH_INFO`, and every
  other header as `HTTP_<NAME>` (uppercase, `-` becomes `_`). Content-Type and
  Content-Length are not repeated as `HTTP_*`: they are already `CONTENT_TYPE`
  and `CONTENT_LENGTH` (RFC 3875 4.1.18). The `Proxy` header is dropped:
  `HTTP_PROXY` is read by many HTTP libraries as their outgoing proxy
  ("httpoxy"). `REMOTE_ADDR` and the real `SERVER_PORT` come with the
  integration: `accept()` does not keep the client's address yet. Only Python
  CGI is supported: php-cgi would need `REDIRECT_STATUS` and an absolute
  `SCRIPT_FILENAME`. Environment values are passed through
  unchanged: `SCRIPT_FILENAME` is the router's path as is, so a relative one
  is relative to the launch folder and cannot be opened as is from the
  child's working directory. RFC 3875 defines `PATH_INFO` as the extra path
  after the script name; we provisionally use the whole request path for
  `PATH_INFO` and `SCRIPT_NAME` based on reported tester behavior. This has
  not yet been verified locally; check it with the tester when CGI is wired
  into the server, and revisit both once routing supports `/x.py/extra`.

### C — parser and configuration (questions 11–16)

- **Decided (C5, replaces the earlier config-directory rule):** relative
  `root`, `error_page`, and `upload_store` paths are relative to the folder
  webserv is started from, as with any relative path in a program. CGI
  executable paths must be absolute (C8): the CGI child runs in the script's
  folder, where a relative path would point elsewhere, so the parser rejects
  them. The parser stores every path exactly as written and does no
  resolution: the config-directory rule would need `getcwd`/`realpath` to give
  a stable path, and neither is authorized. Absolute paths stay absolute. The
  default server `root` of `.` means the launch folder. `conf/default.conf`
  uses paths such as `www/site-a`, so webserv must be started from the repo
  root. `index` is a filename within the mapped request directory, and
  redirect targets are URLs, not file paths. Because the paths are relative
  to the launch folder, they are wrong after the CGI child's `chdir`: the
  child gets the script's basename as its argument, and environment values
  are passed through unchanged (see C8 above). Demo assets
  and startup availability checks remain later implementation work.
- **Decided (C4b):** a location path must start with `/`, and two locations
  with the same normalized path in one server are a config error (the same
  path in different servers is fine). A default `location /` is added only if
  the server has no location whose normalized path is `/`. A `cgi` extension
  must start with `.` and contain at least one character after it (`.py`);
  B matches it against the script name's extension, dot included.
- **Decided:** Keep C2's server defaults `root .` and `index index.html`;
  a location without either value inherits that value from its server.
- **Decided:** Accept a positive decimal byte count, optionally followed by
  one NGINX-style suffix: `k`/`K` (×1024) or `m`/`M` (×1048576), so an
  evaluator's `10M` works. Reject zero, signs, other suffixes (`g`, `MB`),
  and overflow, including overflow caused by the suffix. Default
  `client_max_body_size` to 1 MiB (1,048,576 bytes) per server, as in the
  C2 header; a location may override it. B returns 413 for an oversized request.
- **Decided:** Parse the whole file before opening listeners. Reject unknown
  or misplaced directives, wrong argument counts, malformed values, unmatched
  braces, duplicate single-value directives, and duplicate keyed entries.
  Permit repeated `listen`, and distinct `error_page` status codes and `cgi`
  extensions. Require at least one server block; report
  `webserv: <path>: line N: <reason>` on stderr and exit non-zero on a config error. **Decided:** each server must have
  an explicit `listen`; reject an empty or listener-less block instead of
  adding a fallback. A then performs the resolved endpoint checks in A8
  before any bind; bind failures still require cleanup and a non-zero exit.
- **Decided:** Support whitespace, braces, semicolons, unquoted tokens, and
  `#` comments to end of line. Reject quoting and escaping for now, and
  document that paths and targets cannot contain spaces.
- **Decided:** With no argument, load `conf/default.conf`; an explicit
  argument selects another config file. Missing/unreadable config is a
  startup error (`webserv: cannot read config file '<path>'`, exit 1).
- **Decided:** Demo files and directories (sample sites, error page, upload
  directory, CGI script) are later work and do not block this format. Kunlei
  owns them. `cgi-bin/test.py` (added by #73) is the CGI test script; the
  demo scripts for the evaluation (one per check, #118) sit next to it and
  are listed in `conf/eval/README.md`.

### C2 — runtime structures (decided in #26 review)

These rules come from A's and B's review of the C2 headers and bind the code
that uses them.

- `ServerConfig` and `LocationConfig` objects are built once by the parser and
  never modified, added to, or resized afterwards. `Client` keeps a
  `const ServerConfig*`, and route code may keep pointers into `locations`,
  so later changes could leave dangling pointers.
- `CgiProcess` owns the parent-side pipe fds and the child process. It cannot
  be copied. Its destructor closes any open fd and kills and reaps a child not
  yet reaped, because `Client` holds it in a `std::unique_ptr` and drops it on
  disconnect. Code that closes an fd early or reaps the child sets that field
  to `-1`.
- `CgiProcess::start_time` uses `std::chrono::steady_clock`, the same clock
  as `Client::lastActivity`, so one timeout sweep can check both.

### C9 — CGI output (agreed in #88)

`parseCgiOutput` (`include/CgiOutput.hpp`) turns the stdout of a finished CGI
script into a `Response`. It does no I/O and never looks at the exit status.

- **Who does what:** A collects stdout until EOF, enforcing only
  `CGI_MAX_OUTPUT` (128 MiB, head and body) while reading, then reaps the
  child and calls the parser. When it returns false, A sends
  `errorResponse(502, server)`. The parser checks the head limit
  (`CGI_MAX_HEAD`, 8 KiB with its blank line) and the total limit again.
  Timeouts (504), crashes and the kill and reap are C10 (#89, below).
- **Head:** lines end with LF or CRLF, and a blank line must end the head
  (EOF before it is an error). Names are tokens, matched case-insensitively;
  forwarded headers keep the script's casing. Folded lines, lines without
  `:`, control characters (a tab is allowed in values) and duplicate names
  (so two `Set-Cookie` in v1) are errors.
- **Body:** kept byte for byte and moved into `Response.body`; `filePath`
  stays empty.
- **Status:** three digits in 200–599, optionally followed by space or tab
  and a reason phrase, which is dropped (A writes its own with
  `reasonPhrase()`). No `Status` means 200. 205 and 304 are not supported.
- **Content-Type** is required, even with an empty body, except for 204 and
  for redirects without a body.
- **Content-Length**, if sent, must be digits without overflow and match the
  body size exactly; it is never forwarded (A writes it). 204 must have an
  empty body and no `Content-Length`. Sending 204 without `Content-Length` is
  B12's change to the response writer (pending).
- **Location:**
  - No Status and an absolute `http(s)://` URL with no body gives 302.
  - 301, 302, 303, 307 and 308 need a Location that is an absolute URL or
    starts with `/`.
  - 201 with Location follows the ordinary document rules.
  - Not supported in v1 (error): a local redirect (`Location: /path` with no
    Status), Location with any other status, Location with no Status and a
    body, and a redirect status without Location.
- **Dropped:** `Connection`, `Keep-Alive`, `Proxy-Connection`, `TE`,
  `Trailer` and `Upgrade` (A decides the connection). `Transfer-Encoding` is
  an error.

### C10 — CGI errors and timeouts (#89)

- **Missing or unreadable script:** 404 or 403 from `checkFile()` before
  anything is started (B16).
- **Crash or error exit:** a child killed by a signal or exiting non-zero
  gets 502, even if its output parses. It may have died in the middle of a
  body without `Content-Length`, which would otherwise be sent as a complete
  200. A failed `execve` (bad interpreter) is an exit 1, so 502 too.
- **Garbage output:** `parseCgiOutput` refuses it, 502 (C9).
- **Too much output:** over `CGI_MAX_OUTPUT`, 502 at once.
- **Timeout:** a CGI still running 30 s after `start_time` gets 504,
  counted from the start, not from the last output. This also covers a
  script that closed its stdout and keeps running.
- **Kill and reap:** after EOF the child is reaped with
  `waitpid(WNOHANG)`, retried every round. On a 502 for too much output or a
  504, `Client::cgi` is reset: `~CgiProcess` sends `SIGKILL` and reaps with a
  blocking `waitpid`, which returns at once because `SIGKILL` cannot be
  caught or ignored. `SIGCHLD` keeps its default, so `waitpid` can still
  collect the status.

## Still open

- **URL decoding of upload filenames:** no proposal yet. Decide whether a
  filename taken from the URI is percent-decoded before the directory part is
  removed (decoding first prevents `..%2F` tricks), and who implements it (B).

The original questions are kept below for reference; each is answered in
**Decisions** above.

## Original questions

### A — listening sockets and server selection

1. Does `listen` accept only IPv4 `address:port`, or also `port` alone,
   hostnames, and IPv6? Does `0.0.0.0` mean all IPv4 interfaces?
2. May one `server` contain multiple `listen` directives? May two servers
   share an address/port pair? If so, how is the server selected without
   requiring optional virtual-host support?

   **Decided (A):** Multiple listeners are allowed,
   but duplicate resolved interface:port pairs and wildcard overlaps are
   startup errors. A8 checks all resolved endpoints before any `bind()`.
   C validates listen syntax, port range, and presence in each server.
   Each listening fd selects exactly one ServerConfig.
3. What should happen when a configured address or port cannot be bound:
   reject the whole config/startup, or continue with other listeners?

### B — requests, routes, and files

4. Is `location` a URL prefix? Should the longest matching prefix win, and
   must `/images` match `/images/a.png` but not `/images-old/a.png`?

   **Decided (B and C):** Yes to all three. The parser removes a
   trailing `/` from location paths (except `/`) and adds a default
   `location /` to any server without one.
5. When `location /images { root ../www/img; }` receives
   `/images/a.png`, is the file `../www/img/a.png` (strip the prefix) or
   `../www/img/images/a.png` (keep it)? The project brief's example suggests
   stripping the prefix.
6. Do `root` and `index` inherit from `server` into a `location`? Which
   directives may be set at both levels, and how does an override work?

   **Decided (B and C):** Only `root`, `index` and `client_max_body_size` may
   appear in both `server` and `location`. A value set in a `location` overrides
   the server's, and if it is absent the location uses the server's value.
   `listen` and `error_page` are server-only. `methods`, `autoindex`, `return`,
   `upload_store` and `cgi` are location-only. Putting any directive at the
   wrong level is a config error.
7. What are the default accepted methods and default `autoindex` value?
   Which status is sent for a method excluded by `methods`?

   **Decided (B and C):** If `methods` is absent, the location allows only `GET`.
   `autoindex` defaults to `off`. A request whose method is not in the list
   gets `405 Method Not Allowed` with an `Allow` header listing the allowed
   methods (HTTP requires that header on a 405). Method names are uppercase
   `GET`, `POST`, `DELETE`; anything else in `methods` is a config error.
8. If `return` is set, does it take precedence over static files, uploads,
   and CGI? Which redirect statuses and target forms are supported?
9. Is `upload_store` alone enough to enable uploads? How are upload filenames
   chosen, and does it apply to POST only or also another method?
10. Does `cgi` match the extension of the requested script path? Which
    methods may invoke it, and where is the CGI process's working directory?

### C — parser, validation, and shared decisions

11. Are paths resolved relative to the config file's directory, the process's
    working directory, or required to be absolute? Must paths exist at startup?

    **Decided (C5):** Relative paths are relative to the folder webserv is
    started from, including the default `root .`; absolute paths stay
    absolute. (This replaces the earlier config-directory rule.)
    Demo assets and availability checks remain later implementation work.
12. Should sizes be decimal byte counts only, or also units such as `1M`?
    What is the default body-size limit if the directive is absent?

    **Decided:** Positive decimal bytes, optionally with a `k`/`K` or `m`/`M`
    suffix as in NGINX; default 1048576 bytes per server. Reject zero,
    signs, other suffixes, and overflow.
13. What should happen for unknown, duplicate, misplaced, or malformed
    directives, an empty `server`, and an unmatched brace? Prefer a startup
    error with a line number if the team agrees.

    **Decided (missing listen):** Every server requires an explicit
    `listen`. Report `webserv: <path>: line N: server block has no listen directive` and
    exit non-zero; do not insert a default listener.
14. Are comments, quoted paths containing spaces, and escaping needed now?
    The sample uses only `#` comments and unquoted paths.
15. Should `./webserv` load `conf/default.conf` by default when no path is
    supplied, or should it require an explicit path?
16. Which example files and directories should the team eventually add, and
    who will own that work? This decision does not block discussion of the
    format now.

## Review checklist

- [x] A's listener and server-selection answers are adopted.
- [x] B's route and response answers are adopted, including the upload filename and overwrite rules.
- [x] C1's defaults, launch-folder-relative paths (C5), and explicit-`listen` rule are decided; the document and illustrative config reflect them.
- [x] The C2 structure agreements from #26 are decided (path normalization, default `location /`, `Method` enum, immutable configs, `CgiProcess` ownership and clock).
- [x] All ten directives have decided syntax, scope, defaults, and an example.
- [x] Demo-asset owner is decided (Kunlei).
- [ ] Still-open items (URL decoding of upload filenames) are decided.
