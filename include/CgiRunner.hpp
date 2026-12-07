#ifndef CGI_RUNNER_HPP
#define CGI_RUNNER_HPP

#include <string>

#include "CgiProcess.hpp"

// Starts one CGI child: `interpreter script`, with the request body on its
// stdin and its response on its stdout, through two pipes.
//
// Preconditions:
// - The fd invariant of FdLimits.hpp holds: every open fd is below MAX_FDS,
//   and fds 0, 1 and 2 are open.
// - cgi has no child and no fds yet (pid, input_fd and output_fd are -1).
// - envp is a null-terminated array; an empty environment is
//   char *envp[] = {nullptr};
//
// Returns false if preparation failed (pipe, a pipe end >= MAX_FDS, fcntl,
// fork). Everything acquired was closed and cgi is unchanged.
//
// Returns true when the child and the parent-side pipes exist. That does not
// mean execve() succeeded: a bad interpreter shows up as EOF on output_fd and
// a non-zero exit status. On true, pid, input_fd, output_fd and start_time
// are set, output_buffer is cleared and body_bytes_written is 0.
//
// input_fd and output_fd are non-blocking. The caller must only write to
// input_fd or read from output_fd after poll() reports it ready, close
// input_fd once the whole body is written (at once for an empty body) so the
// script sees EOF, read output_fd until EOF, and reap the child. A closed fd
// or a reaped pid is set to -1, as CgiProcess requires.
//
// The child keeps fd 0 (stdin pipe), fd 1 (stdout pipe) and fd 2 (stderr, so
// script errors reach the server's log), and closes 3 .. MAX_FDS-1 before
// execve(). If dup2() or execve() fails, the child calls std::exit(1).
bool startCgi(CgiProcess &cgi, const std::string &interpreter,
	const std::string &script, char *const envp[]);

#endif
