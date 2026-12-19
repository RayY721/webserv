"""Tests for B15: request bodies (Content-Length and chunked), through request_dump.
The header refusals (400, 501, 413 from Content-Length) are B13's, in test_body_limit.py."""

import subprocess
import tempfile

from helpers import ROOT, TIMEOUT

DUMP = ROOT / "request_dump"

HEAD = b"POST / HTTP/1.1\r\nHost: a\r\n"
CHUNKED = HEAD + b"Transfer-Encoding: chunked\r\n\r\n"


def dump(raw, bytewise=False, limit=None):
    """Gives the request bytes to request_dump and returns the lines from the body on."""
    subprocess.run(["make", "-s", "request_dump"], cwd=ROOT, check=True, timeout=60)
    with tempfile.NamedTemporaryFile("wb") as request:
        request.write(raw)
        request.flush()
        command = [str(DUMP), request.name]
        if bytewise:
            command.append("--bytewise")
        if limit is not None:
            command.append(f"--limit={limit}")
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True,
                                timeout=TIMEOUT)
    assert result.returncode == 0, result.stderr
    lines = result.stdout.splitlines()
    starts = [i for i, line in enumerate(lines) if line.startswith("body ")]
    assert starts, lines
    return lines[starts[0]:]


def both(raw, limit=None):
    """The result with the whole body in one call, after checking byte by byte gives the same."""
    whole = dump(raw, limit=limit)
    assert dump(raw, bytewise=True, limit=limit) == whole, raw
    return whole


def body(size, shown, left=0):
    """The lines request_dump prints for a complete body."""
    return ["body done", f"body_size {size}", f"body_bytes {shown}", f"left {left}"]


# --- "arrives complete, without chunk markers" ---

def test_chunked_body_is_decoded():
    raw = CHUNKED + b"4\r\nWiki\r\n6\r\npedia \r\n0\r\n\r\n"
    assert both(raw) == body(10, "Wikipedia ")


def test_crlf_inside_chunk_data_is_kept():
    raw = CHUNKED + b"4\r\na\r\nb\r\n0\r\n\r\n"
    assert both(raw) == body(4, "a\\x0d\\x0ab")


def test_binary_chunk_data_is_kept():
    raw = CHUNKED + b"3\r\n\x00\x01z\r\n0\r\n\r\n"
    assert both(raw) == body(3, "\\x00\\x01z")


def test_hex_sizes_in_any_case():
    data = b"0123456789"
    for size in [b"a", b"A", b"0a", b"00A"]:
        raw = CHUNKED + size + b"\r\n" + data + b"\r\n0\r\n\r\n"
        assert both(raw) == body(10, "0123456789"), size


def test_chunk_extensions_are_ignored():
    raw = CHUNKED + b"4;name=value\r\nWiki\r\n0;last\r\n\r\n"
    assert both(raw) == body(4, "Wiki")


def test_trailers_are_discarded():
    raw = CHUNKED + b"4\r\nWiki\r\n0\r\nX-Trailer: 1\r\nX-Other: 2\r\n\r\n"
    assert both(raw) == body(4, "Wiki")


def test_empty_chunked_body():
    assert both(CHUNKED + b"0\r\n\r\n") == body(0, "")


def test_transfer_encoding_is_case_insensitive():
    raw = HEAD + b"Transfer-Encoding: Chunked\r\n\r\n4\r\nWiki\r\n0\r\n\r\n"
    assert both(raw) == body(4, "Wiki")


def test_bare_lf_ends_a_line_like_nginx():
    """Like the head: a "\\n" without "\\r" before it is accepted everywhere (RFC 9112, 2.2)."""
    for raw in [
        CHUNKED + b"4\nWiki\r\n0\r\n\r\n",                    # after the size
        CHUNKED + b"4\r\nWiki\n0\r\n\r\n",                    # after the data
        CHUNKED + b"4\r\nWiki\r\n0\r\nX-Trailer: 1\n\r\n",    # after a trailer
        CHUNKED + b"4\r\nWiki\r\n0\r\n\n",                    # the empty line at the end
        CHUNKED + b"4\nWiki\n0\nX-Trailer: 1\n\n",            # everywhere
    ]:
        assert both(raw) == body(4, "Wiki"), raw


def test_spaces_after_the_size_are_ignored_like_nginx():
    """RFC 9112 allows spaces and tabs between the size and ";"; NGINX also without ";"."""
    for size in [b"4 ", b"4\t", b"4 \t ", b"4 ;x=1", b"4\t;x=1"]:
        raw = CHUNKED + size + b"\r\nWiki\r\n0\r\n\r\n"
        assert both(raw) == body(4, "Wiki"), size


# --- Content-Length bodies, and requests without a body ---

def test_content_length_body():
    raw = HEAD + b"Content-Length: 9\r\n\r\nname=Luis"
    assert both(raw) == body(9, "name=Luis")


def test_no_body():
    assert dump(b"GET / HTTP/1.1\r\nHost: a\r\n\r\n") == ["body none", "left 0"]
    assert dump(HEAD + b"Content-Length: 0\r\n\r\n") == ["body none", "left 0"]


def test_bytes_after_the_body_stay_in_the_buffer():
    """They are not part of the body. webserv closes after each response, so it never uses them."""
    after = b"GET / HTTP/1.1\r\n"
    assert both(CHUNKED + b"4\r\nWiki\r\n0\r\n\r\n" + after) == body(4, "Wiki", left=len(after))
    assert both(HEAD + b"Content-Length: 4\r\n\r\nWiki" + after) == body(4, "Wiki", left=len(after))


# --- "chunks split across several recv()s": every case above also runs byte by byte ---

def test_incomplete_body_needs_more():
    for raw in [
        CHUNKED + b"4\r\nWi",                  # inside a chunk's data
        CHUNKED + b"4\r\nWiki\r",              # half of the CRLF after the data
        CHUNKED + b"4\r\nWiki",                # nothing yet after the data
        CHUNKED + b"4",                        # size line without its end
        CHUNKED + b"4\r\nWiki\r\n0\r\n",       # no empty line after the 0 chunk
        CHUNKED + b"0\r\nX-Trailer: 1\r\n",    # trailer without the empty line
        HEAD + b"Content-Length: 9\r\n\r\nname",
    ]:
        assert both(raw)[0] == "body need_more", raw


# --- Broken chunk framing: 400 ---

def test_bad_chunk_framing_gives_400():
    for raw in [
        CHUNKED + b"zz\r\nWiki\r\n0\r\n\r\n",                     # size is not hex
        CHUNKED + b"\r\nWiki\r\n0\r\n\r\n",                       # empty size line
        CHUNKED + b"-4\r\nWiki\r\n0\r\n\r\n",                     # sign before the size
        CHUNKED + b" 4\r\nWiki\r\n0\r\n\r\n",                     # space before the size
        CHUNKED + b"   \r\nWiki\r\n0\r\n\r\n",                    # only spaces, no size
        CHUNKED + b"4\r\nWikiXX0\r\n\r\n",                        # no CRLF after the data
        CHUNKED + b"4\r\nWiki\rX0\r\n\r\n",                       # "\r" not followed by "\n"
        CHUNKED + b"4\r\nWiki\r\r\n0\r\n\r\n",                    # two "\r" before the "\n"
        CHUNKED + b"FFFFFFFFFFFFFFFFFFFF\r\nWiki\r\n0\r\n\r\n",   # size overflows size_t
    ]:
        assert both(raw)[0] == "body error 400", raw


def test_line_over_8_kb_gives_400():
    """A size or trailer line that never ends must not fill the memory."""
    long = b"a" * 9000
    for raw in [
        CHUNKED + b"4;" + long + b"\r\nWiki\r\n0\r\n\r\n",       # long chunk extension
        CHUNKED + b"4;" + long,                                  # ... and no line end at all
        CHUNKED + b"0\r\nX-Trailer: " + long + b"\r\n\r\n",       # long trailer
        CHUNKED + b"0\r\nX-Trailer: " + long,                    # ... and no line end at all
    ]:
        assert both(raw)[0] == "body error 400", raw[-20:]


# --- "the decoded size counts toward client_max_body_size": 413 ---

def test_chunked_body_over_the_limit_gives_413():
    raw = CHUNKED + b"4\r\nWiki\r\n5\r\npedia\r\n3\r\nabc\r\n0\r\n\r\n"
    assert both(raw, limit=10)[0] == "body error 413"   # 4 + 5 fit, 3 more does not


def test_chunked_body_at_the_limit_is_accepted():
    raw = CHUNKED + b"4\r\nWiki\r\n5\r\npedia\r\n0\r\n\r\n"
    assert both(raw, limit=9) == body(9, "Wikipedia")


def test_413_comes_before_the_chunk_data():
    """The size line alone is enough: the client does not have to send the data first."""
    assert both(CHUNKED + b"4\r\n", limit=3)[0] == "body error 413"


def test_chunk_size_from_2_pow_59_gives_400_like_nginx():
    """NGINX refuses a chunk size of 2^59 or more as invalid. size_t's largest value
    must not wrap around into a small size either."""
    for size in [b"800000000000000", b"FFFFFFFFFFFFFFFF", b"10000000000000000"]:
        raw = CHUNKED + b"4\r\nWiki\r\n" + size + b"\r\n"
        assert both(raw, limit=10)[0] == "body error 400", size


def test_largest_chunk_size_is_still_a_size():
    """Just below 2^59 is a valid size, so it is only too large for the limit."""
    raw = CHUNKED + b"4\r\nWiki\r\n7FFFFFFFFFFFFFF\r\n"
    assert both(raw, limit=10)[0] == "body error 413"
