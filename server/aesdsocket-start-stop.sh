#!/bin/sh

# Assign the path to the aesdsocket executable to a variable for easy reference.
SOCKET_DAEMON=/usr/bin/aesdsocket

# Starts aesdsocket in daemon mode.
# -S tells start-stop-daemon to start the process.
# -q suppresses its normal status messages while -x identifies the exact executable.
# Everything after "--" is passed to aesdsocket; "-d" enables daemon mode.
# The function returns success only when start-stop-daemon successfully starts the process.
start_socket()
{
	printf 'Starting aesdsocket: '
	if start-stop-daemon -S -q -x "$SOCKET_DAEMON" -- -d; then
		echo "OK"
	else
		echo "FAIL"
		return 1
	fi
}

# Stops aesdsocket and waits for it to exit completely.
# -K tells start-stop-daemon to stop the process matched by -x.
# -s TERM sends SIGTERM so aesdsocket can run its signal-handler cleanup.
# -t tests whether the process is still running. This poll avoids returning before
# aesdsocket has closed its socket and deleted /var/tmp/aesdsocketdata.
# The process is given up to ten seconds to exit; a timeout reports failure.
stop_socket()
{
	printf 'Stopping aesdsocket: '
	# Sends SIGTERM to the process and returns success if the process was found and signaled.
	if ! start-stop-daemon -K -q -o -s TERM -x "$SOCKET_DAEMON"; then
		echo "FAIL"
		return 1
	fi

	attempt=0
	# Polls the process every second to see if it has exited, up to ten seconds.
	while start-stop-daemon -K -q -t -x "$SOCKET_DAEMON"; do
		if [ "$attempt" -ge 10 ]; then
			echo "FAIL"
			return 1
		fi
		sleep 1
		attempt=$((attempt + 1))
	done
	echo "OK"
}

# Buildroot startup/shutdown scripts call this script with one argument.
# "start" launches aesdsocket, "stop" performs graceful termination, and
# "restart" stops the existing process before starting a fresh instance.
# If no valid argument is supplied, print the supported operations and exit.
case "${1:-}" in
	start)
		start_socket
		;;
	stop)
		stop_socket
		;;
	restart)
		stop_socket && start_socket
		;;
	*)
		echo "Usage: $0 {start|stop|restart}" >&2
		exit 1
		;;
esac