"""Checks on the config layer, through the config_dump test helper."""

import subprocess
import tempfile

from helpers import ROOT, TIMEOUT

DUMP = ROOT / "config_dump"
CONFIG = "conf/default.conf"


def run_dump(*args):
    subprocess.run(["make", "-s", "config_dump"], cwd=ROOT, check=True, timeout=60)
    return subprocess.run(
        [str(DUMP), *args],
        cwd=ROOT,
        capture_output=True,
        text=True,
        timeout=TIMEOUT,
    )


def dump_text(mode, text):
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as config:
        config.write(text)
        config.flush()
        return run_dump(mode, config.name)


def dump_tokens_of(text):
    return dump_text("tokens", text)


def dump_servers_of(text):
    return dump_text("servers", text)


def assert_config_error(text, line):
    result = dump_servers_of(text)
    assert result.returncode == 1, f"accepted:\n{text}\n{result.stdout}"
    assert f"line {line}:" in result.stderr, f"{text!r}: {result.stderr}"
    return result.stderr


def test_default_conf_becomes_tokens_with_line_numbers():
    result = run_dump("tokens", CONFIG)
    assert result.returncode == 0, result.stderr
    lines = result.stdout.splitlines()
    assert lines[0] == "5\tWord\tserver", "comments must be skipped"
    assert lines[1] == "5\tOpenBrace\t{"
    assert "6\tWord\t127.0.0.1:8080" in lines
    assert "6\tSemicolon\t;" in lines
    assert lines[-1].endswith("\tCloseBrace\t}")


def test_symbols_are_split_from_words():
    result = dump_tokens_of("server{listen 80;}")
    assert result.stdout.splitlines() == [
        "1\tWord\tserver",
        "1\tOpenBrace\t{",
        "1\tWord\tlisten",
        "1\tWord\t80",
        "1\tSemicolon\t;",
        "1\tCloseBrace\t}",
    ]


def test_comment_ends_at_newline():
    result = dump_tokens_of("root a; # root b;\nindex c;")
    assert result.stdout.splitlines() == [
        "1\tWord\troot",
        "1\tWord\ta",
        "1\tSemicolon\t;",
        "2\tWord\tindex",
        "2\tWord\tc",
        "2\tSemicolon\t;",
    ]


def test_quote_is_rejected_with_its_line():
    result = dump_tokens_of('server {\n    root "my site";\n}')
    assert result.returncode == 1
    assert "line 2" in result.stderr


def test_default_conf_becomes_servers():
    result = run_dump("servers", CONFIG)
    assert result.returncode == 0, result.stderr
    assert result.stdout.splitlines() == [
        "server",
        "listen 127.0.0.1 8080",
        "root www/site-a",
        "index index.html",
        "error_page 404 www/errors/404.html",
        "client_max_body_size 1048576",
        "location /",
        "methods GET",
        "autoindex off",
        "location /uploads",
        "methods GET POST DELETE",
        "autoindex on",
        "root www/uploads",
        "upload_store www/uploads",
        "location /old",
        "methods GET",
        "autoindex off",
        "return 301 /new",
        "location /cgi-bin",
        "methods GET POST",
        "autoindex off",
        "root cgi-bin",
        "cgi .py /usr/bin/python3",
        "server",
        "listen 127.0.0.1 8081",
        "root www/site-b",
        "index index.html",
        "client_max_body_size 1048576",
        "location /",
        "methods GET",
        "autoindex off",
    ]


def test_server_defaults_and_listen_forms():
    result = dump_servers_of(
        "server {\n"
        "    listen 80;\n"
        "    listen localhost:8080;\n"
        "    error_page 500 a.html;\n"
        "    error_page 404 b.html;\n"
        "}"
    )
    assert result.returncode == 0, result.stderr
    assert result.stdout.splitlines() == [
        "server",
        "listen 0.0.0.0 80",
        "listen localhost 8080",
        "root .",
        "index index.html",
        "error_page 404 b.html",
        "error_page 500 a.html",
        "client_max_body_size 1048576",
        "location /",
        "methods GET",
        "autoindex off",
    ]


def test_server_without_listen_is_rejected():
    stderr = assert_config_error("\nserver {\n    root a;\n}", 2)
    assert "no listen" in stderr


def test_bad_listen_values_are_rejected():
    for value in ["0", "65536", "99999999999999999999999", "abc", "-1",
                  "1.2.3:80", "256.0.0.1:80", "127.0.0.1:", ":80", "a:80"]:
        assert_config_error(f"server {{\n    listen {value};\n}}", 2)


def test_body_size_suffixes():
    cases = {"10M": 10485760, "10m": 10485760, "512k": 524288,
             "512K": 524288, "100": 100}
    for value, expected in cases.items():
        result = dump_servers_of(
            f"server {{\n    listen 80;\n    client_max_body_size {value};\n}}")
        assert result.returncode == 0, result.stderr
        assert f"client_max_body_size {expected}" in result.stdout.splitlines()


def test_bad_body_sizes_are_rejected():
    for value in ["0", "0M", "-1", "+5", "M", "1G", "1MB", "1 M", "M1",
                  "99999999999999999999999", "17592186044416M"]:
        assert_config_error(
            f"server {{\n    listen 80;\n    client_max_body_size {value};\n}}", 3)


def test_body_size_errors_quote_the_original_value():
    cases = {"1KM": "invalid client_max_body_size '1KM'",
             "17592186044416M": "client_max_body_size '17592186044416M' is too large"}
    for value, message in cases.items():
        stderr = assert_config_error(
            f"server {{\n    listen 80;\n    client_max_body_size {value};\n}}", 3)
        assert message in stderr, stderr


def test_bad_error_pages_are_rejected():
    assert_config_error("server {\n    listen 80;\n    error_page 404;\n}", 3)
    assert_config_error("server {\n    listen 80;\n    error_page 399 a;\n}", 3)
    assert_config_error("server {\n    listen 80;\n    error_page 600 a;\n}", 3)


def test_duplicates_are_rejected():
    assert_config_error("server {\n    listen 80;\n    root a;\n    root b;\n}", 4)
    assert_config_error(
        "server {\n    listen 80;\n    error_page 404 a;\n    error_page 404 b;\n}", 4)


def test_wrong_directives_are_rejected():
    stderr = assert_config_error("server {\n    listen 80;\n    methods GET;\n}", 3)
    assert "not allowed" in stderr
    stderr = assert_config_error("server {\n    listen 80;\n    lisen 81;\n}", 3)
    assert "unknown" in stderr
    assert_config_error("server {\n    listen 80 81;\n}", 2)


def test_broken_structure_is_rejected():
    assert_config_error("server {\n    listen 80\n}", 2)
    assert_config_error("server {\n    listen 80;\n", 2)
    assert_config_error("server {\n    listen 80;\n}\n}", 4)
    assert_config_error("server\nlisten 80;", 1)
    assert_config_error("listen 80;", 1)
    assert_config_error("# only a comment\n", 1)
    assert_config_error("server {\n    listen 80;\n    location / {\n", 3)


def locations_of(body, listen="80"):
    """Parses one server with the given location text; returns lines after the server fields."""
    result = dump_servers_of(f"server {{\n    listen {listen};\n{body}}}")
    assert result.returncode == 0, result.stderr
    lines = result.stdout.splitlines()
    return lines[lines.index("client_max_body_size 1048576") + 1:]


def test_location_paths_are_normalized():
    assert locations_of("location /uploads/ { }\nlocation / { }\n") == [
        "location /uploads", "methods GET", "autoindex off",
        "location /", "methods GET", "autoindex off",
    ], "a server with its own / must not get a second one"


def test_location_defaults_and_added_root():
    assert locations_of("location /x { }\n") == [
        "location /x", "methods GET", "autoindex off",
        "location /", "methods GET", "autoindex off",
    ]


def test_methods_replace_the_default_get():
    lines = locations_of("location / {\n    methods POST;\n}\n")
    assert lines[1] == "methods POST"


def test_location_values():
    assert locations_of(
        "location / {\n"
        "    index home.html;\n"
        "    cgi .py /usr/bin/python3;\n"
        "    cgi .sh /bin/sh;\n"
        "}\n"
    ) == [
        "location /", "methods GET", "autoindex off", "index home.html",
        "cgi .py /usr/bin/python3", "cgi .sh /bin/sh",
    ]


def test_relative_cgi_executable_is_rejected():
    """The CGI child runs in the script's folder (#74), so a relative
    executable would be looked up from there."""
    stderr = assert_config_error(
        "server {\n    listen 80;\n    location / {\n        cgi .py python3;\n    }\n}", 4)
    assert "cgi executable must be an absolute path 'python3'" in stderr


def test_every_redirect_code_is_accepted():
    for code in [301, 302, 303, 307, 308]:
        lines = locations_of(f"location / {{\n    return {code} /new;\n}}\n")
        assert f"return {code} /new" in lines


def test_same_path_in_different_servers_is_accepted():
    result = dump_servers_of(
        "server {\n    listen 80;\n    location /a { }\n}\n"
        "server {\n    listen 81;\n    location /a { }\n}\n")
    assert result.returncode == 0, result.stderr
    assert result.stdout.splitlines().count("location /a") == 2


def test_duplicates_are_tracked_per_location():
    lines = locations_of("location /a {\n    root x;\n}\nlocation /b {\n    root y;\n}\n")
    assert "root x" in lines and "root y" in lines


def test_body_size_in_a_location():
    lines = locations_of("location /a {\n    client_max_body_size 2k;\n}\nlocation /b { }\n")
    sizes = [line for line in lines if line.startswith("client_max_body_size")]
    assert sizes == ["client_max_body_size 2048"]    # only /a has its own


def location_error(body, line):
    return assert_config_error(f"server {{\n    listen 80;\n{body}}}", line)


def test_duplicate_locations_are_rejected():
    location_error("location /uploads { }\nlocation /uploads/ { }\n", 4)
    location_error("location / { }\nlocation / { }\n", 4)


def test_bad_location_structure_is_rejected():
    location_error("location / {\n    ;\n}\n", 4)
    location_error("location / {\n    {\n}\n", 4)
    stderr = location_error("location / {\n    location /a { }\n}\n", 4)
    assert "nested" in stderr
    location_error("location uploads { }\n", 3)
    location_error("location\n{ }\n", 3)
    location_error("location / {\n    methods GET\n}\n", 4)


def test_bad_location_directives_are_rejected():
    for directive in ["methods get;", "methods PUT;", "methods GET GETT;", "methods;",
                      "return 200 /x;", "return 304 /x;", "return 301;",
                      "autoindex yes;", "autoindex;",
                      "cgi py /usr/bin/python3;", "cgi . /usr/bin/python3;",
                      "cgi .py;", "upload_store a b;", "lisen 80;",
                      "client_max_body_size 0;", "client_max_body_size;"]:
        location_error(f"location / {{\n    {directive}\n}}\n", 4)


def test_server_directives_are_rejected_in_a_location():
    for directive in ["listen 81;", "error_page 404 a;"]:
        stderr = location_error(f"location / {{\n    {directive}\n}}\n", 4)
        assert "not allowed" in stderr


def test_duplicates_in_a_location_are_rejected():
    for first, second in [("root a;", "root b;"), ("methods GET;", "methods POST;"),
                          ("cgi .py /a;", "cgi .py /b;"), ("autoindex on;", "autoindex off;"),
                          ("client_max_body_size 5;", "client_max_body_size 6;")]:
        location_error(f"location / {{\n    {first}\n    {second}\n}}\n", 5)

def test_more_redirect_codes_are_rejected():
    for value in ["300 /x", "305 /x", "306 /x", "309 /x", "3000 /x", "301x /x", "301 /a /b"]:
        location_error(f"location / {{\n    return {value};\n}}\n", 4)


def test_more_duplicates_in_a_location_are_rejected():
    for directive in ["index a;", "return 301 /a;", "upload_store a;"]:
        location_error(f"location / {{\n    {directive}\n    {directive}\n}}\n", 5)


def test_several_trailing_slashes_are_removed():
    assert locations_of("location /a// { }\n")[0] == "location /a"


def test_incomplete_location_is_rejected():
    location_error("location /a;\n", 3)
    location_error("location /a /b { }\n", 3)
    location_error("location /a\nroot x;\n", 3)
    assert_config_error("server {\n    listen 80;\n    location", 3)
    assert_config_error("server {\n    listen 80;\n    location /a", 3)


def test_duplicate_location_reports_its_own_line():
    location_error("location /a { }\nlocation /a {\n    root x;\n}\n", 4)