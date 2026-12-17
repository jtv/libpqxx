#! /bin/bash

# Install packages we need to get a full test run working.
#
# Must be run with root privileges.  This is meant for use in disposable
# containers and VMs.
#
# Usage: install-deps.sh <system> <compiler> [extra OS packages...]
#
# Where <system> is one of the environments for which this script works:
# * alpine
# * archlinux (deprecated)
# * archlinux-coverage (for running test coverage analysis)
# * debian
# * debian-lint (for running full lint)
# * fedora
# * macos
# * ubuntu
# * ubuntu-codeql (for CodeQL analysis)
# * ubuntu-valgrind (for running Valgrind tests)
# * windows
#
# The script outputs shell commands that you'll need to "source" in your own
# shell process, to set variables and such.  It sets CXX to the C++ compiler,
# and variables controlling the database.
#
# It also logs package installation to /tmp/install.log.

set -Cue -o pipefail


PROFILE="$1"
COMPILER="$2"
EXTRA_PACKAGES=("${@:3}")


# For Debian-flavoured distros:
export DEBIAN_FRONTEND=noninteractive TZ=UTC

# Install log.  We upload this as an artefact for debugging.
LOG="/tmp/install.log"


# Log identifying information for the current operating system.
#
# Pass the profilename: alpine, debian, fedora, etc.
identify() {
    local sysname="$1"
    (
        echo "Basic OS information ($sysname):"
        case "$sysname" in
            macos)
                sw_vers
                ;;
            windows)
	        # For some reason this isn't coming through on Windows.  :-/
                systeminfo
                ;;
            *)
	        # On Linux systems it's nice and uniform.
                cat /etc/os-release
                ;;
        esac
        echo
    ) >>"$LOG" 2>&1
}


# Common case: OS package we need to install to get compiler $1.
#
# If $1 equals "clang++", print $2 (or "clang" by default).  If $1 equals
# "g++", print $3 (or "gcc" by default).  Otherwise, fail.
compiler_pkg() {
    local compiler="$1"
    case "$1" in
        clang++)
            echo "${2:-clang}"
            ;;
        g++)
            echo "${3:-gcc}"
            ;;
        *)
            echo >&2 "Unsupported compiler: '$compiler'."
            exit 1
            ;;
    esac
}


# Install packages using apt.  Includes database update.
apt_install() {
    (
        apt-get -q update
        apt-get -qy install "$@"
    ) >>"$LOG"
}


# Install packages using Homebrew.
brew_install() {
    brew install --quiet "$@" >>"$LOG"
}


# Install packages using dnf.
dnf_install() {
    dnf -qy install "$@" >>"$LOG"
}


# Install packages using pacman.  Includes database update.
pacman_install() {
    pacman --noconfirm -qSuy --needed "$@" >>"$LOG"
}


PKGS_ALL_AUTOTOOLS=(autoconf autoconf-archive automake libtool)
PKGS_ALPINE_BASE=(libpq-dev make postgresql python3 which)
PKGS_ARCHLINUX_BASE=(diffutils postgresql-libs python3 uv)
PKGS_ARCHLINUX_AUTOTOOLS=("${PKGS_ALL_AUTOTOOLS[@]}" make)
PKGS_DEBIAN_BASE=(libpq-dev postgresql-server-dev-all python3)
PKGS_DEBIAN_AUTOTOOLS=("${PKGS_ALL_AUTOTOOLS[@]}" make)


install_alpine() {
    local compiler="$1"
    local extra

    identify alpine

    if [ "$compiler" = "g++" ]
    then
        extra=(gcc g++ lld)
    else
        # Alpine supports the sanitizers only with clang, and it requires
        # compiler-rt installed.  Some of the compiler runtime libraries are
        # in musl-dev, and it looks like we need to install gcc either way.
        extra=(binutils clang compiler-rt gcc musl-dev)
    fi

    (
        apk update
        apk upgrade
        apk add \
            "${PKGS_ALPINE_BASE[@]}" "${PKGS_ALL_AUTOTOOLS[@]}" \
            "${EXTRA_PACKAGES[@]}" "${extra[@]}"
    ) >>"$LOG"
    echo "export PGHOST=/run/postgresql"
}


install_archlinux() {
    identify archlinux

    # Do this _before_ installing, because the install may need to terminate
    # its process.
    echo "export PGHOST=/run/postgresql"

    pacman_install \
        "${PKGS_ARCHLINUX_BASE[@]}" "${PKGS_ARCHLINUX_AUTOTOOLS[@]}" \
        postgresql which \
        "$(compiler_pkg "$1")" "${EXTRA_PACKAGES[@]}"
}


# Install Facebook's Infer static analysis tool.
install_archlinux_infer() {
    local infer_ver="1.3.0"
    local downloads="https://github.com/facebook/infer/releases/download"
    local tarball="infer-linux-x86_64-v$infer_ver.tar.xz"
    local url="$downloads/v$infer_ver/$tarball"

    identify archlinux

    if [ "$1" != "g++" ]
    then
        echo >&2 "Facebook's 'infer' only seems to work with g++, not '%1'."
        exit 1
    fi

    pacman_install \
        "${PKGS_ARCHLINUX_BASE[@]}" "${PKGS_ARCHLINUX_AUTOTOOLS[@]}" \
        tzdata wget xz \
        "$(compiler_pkg "$1")" "${EXTRA_PACKAGES[@]}"

    cd /opt
    # This is not idempotent.  I wasn't joking about using a disposable
    # environment.
    wget -q "$url" >>"$LOG"
    tar -xJf "$tarball" >>"$LOG"
    ln -s /opt/infer-*/bin/infer /usr/local/bin/infer
}


# Install for a "lint.sh --full" run (but no actual build).
install_archlinux_lint() {
    identify archlinux

    pacman_install \
        "${PKGS_ARCHLINUX_BASE[@]}" \
        cmake cppcheck make markdownlint python-pyflakes ruff shellcheck \
        which yamllint \
        "$(compiler_pkg "$1")" "${EXTRA_PACKAGES[@]}"
}


install_debian() {
    identify debian

    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" "${PKGS_DEBIAN_AUTOTOOLS[@]}" \
        postgresql \
        "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"

    echo "export PGHOST=/tmp"
    echo "export PATH='$PATH:$HOME/.local/bin'"
    echo "export PGBIN='$(
      find /usr/lib/postgresql/ -maxdepth 2 -name bin -type d |
      sort |
      tail -n1)/'"
}


# Install Facebook's Infer static analysis tool.
install_debian_infer() {
    local infer_ver="1.3.0"
    local downloads="https://github.com/facebook/infer/releases/download"
    local tarball="infer-linux-x86_64-v$infer_ver.tar.xz"
    local url="$downloads/v$infer_ver/$tarball"

    identify debian

    if [ "$1" != "g++" ]
    then
        echo >&2 "Facebook's 'infer' only seems to work with g++, not '%1'."
        exit 1
    fi

    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" "${PKGS_DEBIAN_AUTOTOOLS[@]}" \
        tzdata wget xz-utils \
        "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"

    cd /opt
    # This is not idempotent.  Do this only in a disposable environment.
    wget -q "$url" >>"$LOG"
    tar -xJf "$tarball" >>"$LOG"
    ln -s /opt/infer-*/bin/infer /usr/local/bin/infer
}


# Install for a "lint.sh --full" run (but no actual build).
install_debian_lint() {
    identify debian

    # The markdownlint package is only available from Debian 13 (Trixie)
    # onwards.
    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" \
        clang-tidy cmake cppcheck make markdownlint pipx python3-pyflakes \
        shellcheck which yamllint \
        "$(compiler_pkg "$1")" "${EXTRA_PACKAGES[@]}"

    # Now use pipx to install ruff and uv.
    pipx install ruff uv >>"$LOG"

    # shellcheck disable=SC2016
    echo 'export PATH="$PATH:~/.local/bin"'
}


install_fedora() {
    identify fedora

    dnf_install \
        "${PKGS_ALL_AUTOTOOLS[@]}" \
        libasan libubsan postgresql postgresql-devel postgresql-server \
        python3 uv which \
        "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"

    echo "export PGHOST=/tmp"
}


install_macos() {
    # Looks like our compilers come pre-installed on this image.

    # macOS ships with an older bash version because of licencing issues,
    # and that version treats an empty array as uninitialised!
    #
    # We need a bit of extra syntax to work around this.  This "${A+B}" syntax
    # means "if A is set, use B, otherwise use an empty value."
    local extra=("${EXTRA_PACKAGES[@]+"${EXTRA_PACKAGES[@]}"}")

    identify macos

    brew update  >>"$LOG"
    brew_install \
        "${PKGS_ALL_AUTOTOOLS[@]}" \
        postgresql uv libpq "${extra[@]+"${extra[@]}"}"

    echo "export PGHOST=/tmp PGBIN=/opt/homebrew/bin/"

    # Work around "malloc: nano zone abandoned due to inability to reserve vm
    # space."  Disable "nanozone" pre-allocation.
    echo "export MallocNanoZone=0"
}


install_ubuntu_codeql() {
    identify ubuntu

    # Can't use apt_install here, since we're running it in sudo.
    (
        sudo -E apt-get -q -o DPkg::Lock::Timeout=120 update
        sudo -E apt-get -q install -y -o DPkg::Lock::Timeout=120 \
            cmake git libpq-dev make \
            "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"
    ) >>"$LOG"
}


# Install for a "lint.sh --full" run (but no actual build).
install_ubuntu_lint() {
    identify ubuntu

    # The markdownlint package is only available from Debian 13 (Trixie)
    # onwards.
    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" \
        clang-tidy cmake cppcheck make markdownlint pipx python3-pyflakes \
        shellcheck which yamllint \
        "$(compiler_pkg "$1")" "${EXTRA_PACKAGES[@]}"

    # Now use pipx to install ruff and uv.
    pipx install ruff uv >>"$LOG"

    # shellcheck disable=SC2016
    echo 'export PATH="$PATH:~/.local/bin"'
}


install_ubuntu() {
    identify ubuntu

    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" "${PKGS_DEBIAN_AUTOTOOLS[@]}" \
        postgresql \
        "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"

    echo "export PGHOST=/tmp"
    echo "export PATH='$PATH:$HOME/.local/bin'"
    echo "export PGBIN='$(
        find /usr/lib/postgresql/ -maxdepth 2 -name bin -type d |
        sort |
        tail -n1)/'"
}


install_ubuntu_valgrind() {
    identify ubuntu

    apt_install \
        "${PKGS_DEBIAN_BASE[@]}" \
        cmake ninja-build postgresql valgrind \
        "$(compiler_pkg "$1" clang g++)" "${EXTRA_PACKAGES[@]}"

    echo "export PGHOST=/tmp"
    echo "export PATH='$PATH:$HOME/.local/bin'"
    echo "export PGBIN='$(
          find /usr/lib/postgresql/ -maxdepth 2 -name bin -type d |
	  sort |
	  tail -n1)/'"
}


# This function does not support $EXTRA_PACKAGES.
install_windows() {
    local arch="mingw-w64-ucrt-x86_64"
    local cxxpkg
    local msys="/C/tools/msys64"
    local mingw="$msys/ucrt64"

    identify windows

    cxxpkg="$(compiler_pkg "$1")"
    if [ -n "$cxxpkg" ]
    then
        cxxpkg="$arch-$cxxpkg"
    fi

    # This dumps an unacceptable amount of garbage to stderr, even with the
    # --limit-output option which AFAICT does nothing to limit output (and
    # why is there no --quiet option?).
    #
    # But if we let this run quietly, then it times out.  And we can't let the
    # output go to stdout because that's where we write our variables.  So we
    # let it generate progress information and send the output to stderr.  :-/
    (
        choco install msys2 --limit-output --stoponfirstfailure -y 2>&1 |
            tee -a "$LOG" >&2
    ) || true

    # Hopefully this has set up a working MSYS2.  It seems to terminate with
    # an error status for no good reason.

    # We need the msys version of libpq, because the one we'd get from choco
    # is for MSVC (odd, for a C library).  Ironically Microsoft's own vcpkg is
    # supposed to have a libpq that works with gcc, but it failed to install.
    #
    # The order matters.  We must prefer MinGW binaries over MSYS ones, or we
    # get weird problems like <cstdlib> failing as it tries to include
    # <stdlib.h>.
    export PATH="$mingw/bin:$msys:$msys/usr/bin:$PATH"

    # Now bootstrap the rest using the MSYS shell.  It gets a little messy.
    # Some of these may terminate with an error status as part of normal
    # operation!
    export MSYSTEM=UCRT64
    (
        "$msys/usr/bin/bash.exe" -l -c "pacman --noconfirm -Syuu" || true
        "$msys/usr/bin/bash.exe" -l -c "pacman --noconfirm -Syuu" || true
        "$msys/usr/bin/bash.exe" -l -c "pacman --noconfirm -Syuu" || true
        "$msys/usr/bin/bash.exe" -l -c "pacman --noconfirm -Syuu"
    ) | tee -a "$LOG" >&2

    "$msys/usr/bin/bash.exe" -l -c "
        pacman -S --noconfirm --needed \
            $arch-cmake \
            $arch-ninja \
            $arch-postgresql \
            $arch-toolchain \
            $cxxpkg \
        " | tee -a "$LOG" >&2

cat <<EOF
    export PGHOST=localhost
    export PATH='$PATH'
    export MSYSTEM=UCRT64
    export PGBIN='$mingw/bin/'
EOF
}


if [ -z "${1:-}" ] || [ -z "${2:-}" ]
then
    cat >&2 <<EOF
Usage: $0 <profile> <compiler> [extra packages...]

Where <profile> is usually an OS name, sometimes a combination of OS and
purpose: archlinux, debian-lint, debian, fedora, macos, windows...

And <compiler> is the compiler: g++ or clang++ (or in future perhaps more).
EOF
    exit 1
fi


case "$PROFILE" in
    alpine)
        install_alpine "$COMPILER"
        ;;
    archlinux)
        install_archlinux "$COMPILER"
        ;;
    archlinux-infer)
        install_archlinux_infer "$COMPILER"
        ;;
    archlinux-lint)
        install_archlinux_lint "$COMPILER"
        ;;

    debian)
        install_debian "$COMPILER"
        ;;
    debian-infer)
        install_debian_infer "$COMPILER"
        ;;
    debian-lint)
        install_debian_lint "$COMPILER"
        ;;

    fedora)
        install_fedora "$COMPILER"
        ;;

    macos)
        install_macos "$COMPILER"
        ;;

    ubuntu)
        install_ubuntu "$COMPILER"
        ;;
    # Ubuntu system, but only for the purpose of running a CodeQL scan.
    ubuntu_codeql)
        install_ubuntu_codeql "$COMPILER"
        ;;
    # Ubunt, but only for the purpose of a lint run.
    ubuntu-lint)
        install_ubuntu_lint "$COMPILER"
        ;;
    # Ubuntu, but only for the purpose of running valgrind.
    ubuntu-valgrind)
        install_ubuntu_valgrind "$COMPILER"
        ;;

    windows)
        install_windows "$COMPILER"
        ;;

    *)
        echo >&2 "$0 does not support $1."
        exit 1
        ;;
esac

# Some variable definitions that we may need regardless of OS.
cat <<EOF
export PGDATA=/tmp/db
export CXX="$COMPILER"
EOF

# Skip routine lint check except in the actual lint run.
case "$PROFILE" in
    *lint)
        # We're doing a lint check, which is actually the default.
        # But we only need 1 job per run to do this.
        ;;
    *)
        # Regular job.  Skip redundant lint check.
        echo "export PQXX_LINT=skip"
        ;;
esac
