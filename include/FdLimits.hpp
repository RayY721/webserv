#ifndef FD_LIMITS_HPP
#define FD_LIMITS_HPP

// Shared fd-number limit (module X; A enforces it, C relies on it).
//
// Invariant: at CGI fork time, every fd the server opened is below MAX_FDS,
// and fds 0, 1 and 2 are open. Any newly acquired descriptor with a value
// >= MAX_FDS is closed before it can remain in server state. This is about
// fd numbers, not about how many fds are open: a connection limit alone does
// not keep the numbers low.
//
// A/X establish and keep it for listening sockets and accepted clients; main()
// opens /dev/null on any of 0, 1 and 2 that is closed at startup. Inherited fds
// >= MAX_FDS are not checked. startCgi() checks its own new pipe ends. It lets the
// CGI child close every fd the server opened with one loop over 3 .. MAX_FDS-1.
// Fds opened and closed within one call (static files) never exist at fork
// time; code that keeps such an fd open across poll() iterations must check it.
const int MAX_FDS = 1024;

#endif
