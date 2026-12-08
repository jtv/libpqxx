#! /bin/bash
#
# Run an interactive docker container with the standard options, bind-mounting
# the libpqxx source directory as /mnt/pqxx.
#
# The bind-mount is read-only by default; define WRITABLE=1 to override that
# (any nonempty value will do).
#
# Passes all arguments on to docker, so give, in this order:
#
# 1. Any further command-line options to "docker run", e.g. "--log-level=warn".
# 2. Image name, e.g. "debian:unstable".
# 3. Optional command line to run inside the container, e.g. "ksh".
#
# Your libpqxx path must not contain any commas, or this script will break.
set -Cue -o pipefail

case "${1:-}" in
    -h|--help|'')
        cat <<EOF >&2
Runs an interactive docker container with less typing.

You can run an optional command line inside the container, or it will run an
interactive shell by default.

Usage:
    $0 [docker options] <image> [command line]

Inside the container, the libpqxx source tree will be bind-mounted at
'/mnt/pqxx'.
EOF
        exit 1
        ;;
esac

# (This trick is bash-specific.  It's surprisingly difficult in pure POSIX to
# just get the location of the current script.)
PQXX="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MOUNT=/mnt/pqxx

echo "Running docker with '$PQXX' bind-mounted as '$MOUNT'."

if [ -n "${WRITABLE:-}" ]
then
    READONLY=""
else
    READONLY=",ro"
fi

# The actual work.
docker run -ti --mount "type=bind,src=$PQXX,dst=$MOUNT$READONLY" "$@"
