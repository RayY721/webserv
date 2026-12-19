"""Tests for C11: each config in conf/eval/ shows the evaluation check it is made for.
Pages are compared with the whole file: each site's index.html names the other site in a link."""

from helpers import ROOT, run_webserv, send, webserv

PORT = 8080
SITE_A = (ROOT / "www/site-a/index.html").read_bytes()
SITE_B = (ROOT / "www/site-b/index.html").read_bytes()


def get(path, port=PORT):
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def request(method, path, body="", extra=""):
    if body:
        extra += f"Content-Type: plain/text\r\nContent-Length: {len(body)}\r\n"
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n{body}", port=PORT)


def test_ports_serve_different_sites():
    with webserv("conf/eval/ports.conf", port=PORT):
        assert get("/", 8080).body == SITE_A
        assert get("/", 8081).body == SITE_B
        assert get("/", 8090).body == SITE_B
        for port in (8082, 8083):
            response = get("/", port)
            assert response.status == 200
            assert b"Index of" in response.body


def test_error_page_custom_and_built_in():
    custom = (ROOT / "www/errors/404.html").read_bytes()
    with webserv("conf/eval/error_page.conf", port=PORT):
        response = get("/missing", 8080)
        assert response.status == 404
        assert response.body == custom
        response = get("/missing", 8081)
        assert response.status == 404
        assert response.body != custom


def test_body_limit_refuses_a_big_body():
    with webserv("conf/eval/body_limit.conf", port=PORT):
        response = request("POST", "/cgi-bin/test.py", body="BODY IS HERE write something longer")
        assert response.status == 413


def test_body_limit_accepts_a_small_body():
    with webserv("conf/eval/body_limit.conf", port=PORT):
        response = request("POST", "/cgi-bin/test.py", body="BODY IS HERE")
        assert response.status == 200
        assert response.body.endswith(b"BODY IS HERE")


def test_routes_go_to_different_folders():
    with webserv("conf/eval/routes.conf", port=PORT):
        assert get("/a/").body == SITE_A
        assert get("/b/").body == SITE_B
        assert b"Index of" in get("/list/").body


def test_routes_folder_gives_its_default_file():
    with webserv("conf/eval/routes.conf", port=PORT):
        response = get("/empty/")
        assert response.status == 200
        assert response.body == b""


def test_routes_redirect():
    with webserv("conf/eval/routes.conf", port=PORT):
        response = get("/old")
        assert response.status == 301
        assert response.headers["location"] == "/a/"


def test_methods_delete_with_and_without_permission():
    target = ROOT / "www/uploads/eval_methods.txt"
    target.write_text("delete me")
    try:
        with webserv("conf/eval/methods.conf", port=PORT):
            response = request("DELETE", "/readonly/eval_methods.txt")
            assert response.status == 405
            assert response.headers["allow"] == "GET"
            assert target.exists()
            assert request("DELETE", "/uploads/eval_methods.txt").status == 204
            assert not target.exists()
    finally:
        target.unlink(missing_ok=True)


def test_methods_unknown_method_gets_405_and_server_keeps_running():
    with webserv("conf/eval/methods.conf", port=PORT):
        assert request("FOO", "/").status == 405
        assert get("/").status == 200


def test_duplicate_port_does_not_start():
    result = run_webserv("conf/eval/duplicate_port.conf")
    assert result.returncode == 1
    assert "line 11: 127.0.0.1:8080 conflicts with 127.0.0.1:8080 on line 6" in result.stderr


def test_uploads_form_post_saves_the_same_bytes():
    image = (ROOT / "www/site-a/image.png").read_bytes()
    target = ROOT / "www/uploads/image.png"
    boundary = "----evalboundary"
    body = (f"--{boundary}\r\n"
            'Content-Disposition: form-data; name="file"; filename="image.png"\r\n'
            "Content-Type: image/png\r\n\r\n").encode() + image + f"\r\n--{boundary}--\r\n".encode()
    head = ("POST /uploads/ HTTP/1.1\r\nHost: localhost\r\n"
            f"Content-Type: multipart/form-data; boundary={boundary}\r\n"
            f"Content-Length: {len(body)}\r\n\r\n")
    try:
        with webserv("conf/eval/uploads.conf", port=PORT):
            assert send(head.encode() + body, port=PORT).status == 201
            assert target.read_bytes() == image
            assert get("/uploads/image.png").body == image
    finally:
        target.unlink(missing_ok=True)


def test_uploads_list_download_and_delete():
    target = ROOT / "www/uploads/eval_uploads.txt"
    target.write_text("uploaded")
    try:
        with webserv("conf/eval/uploads.conf", port=PORT):
            assert b"eval_uploads.txt" in get("/uploads/").body
            assert get("/uploads/eval_uploads.txt").body == b"uploaded"
            assert request("DELETE", "/uploads/eval_uploads.txt").status == 204
            assert not target.exists()
    finally:
        target.unlink(missing_ok=True)


def test_cgi_hello_get():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = get("/cgi-bin/hello.py")
        assert response.status == 200
        assert b"Method: GET" in response.body


def test_cgi_query_arguments():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = get("/cgi-bin/query.py?name=lucho")
        assert response.status == 200
        assert response.body == b"Hello, lucho\n"


def test_cgi_env_shows_variables_and_headers():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = send("GET /cgi-bin/env.py HTTP/1.1\r\nHost: localhost\r\nX-Demo: yes\r\n\r\n",
                        port=PORT)
        assert response.status == 200
        lines = response.body.split(b"\n")
        assert b"REQUEST_METHOD=GET" in lines
        assert b"QUERY_STRING=" in lines
        assert b"HTTP_X_DEMO=yes" in lines


def test_cgi_echo_post():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = request("POST", "/cgi-bin/echo.py", body="hello")
        assert response.status == 200
        assert response.body == b"method: POST\nlength: 5\nbody: hello"


def test_cgi_echo_chunked_post_is_decoded():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = send("POST /cgi-bin/echo.py HTTP/1.1\r\nHost: localhost\r\n"
                        "Transfer-Encoding: chunked\r\n\r\n"
                        "3\r\nhel\r\n2\r\nlo\r\n0\r\n\r\n", port=PORT)
        assert response.status == 200
        assert response.body == b"method: POST\nlength: 5\nbody: hello"


def test_cgi_relative_path():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = get("/cgi-bin/relative.py")
        assert response.status == 200
        assert response.body == (ROOT / "cgi-bin/relative.txt").read_bytes()


def test_cgi_status_header():
    with webserv("conf/eval/cgi.conf", port=PORT):
        assert get("/cgi-bin/status.py").status == 201


def test_cgi_error_gets_502_and_server_keeps_running():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = get("/cgi-bin/error.py")
        assert response.status == 502
        assert b"Traceback" not in response.body
        assert get("/cgi-bin/hello.py").status == 200


def test_cgi_page_is_served():
    with webserv("conf/eval/cgi.conf", port=PORT):
        response = get("/cgi.html")
        assert response.status == 200
        assert b'action="/cgi-bin/echo.py"' in response.body
