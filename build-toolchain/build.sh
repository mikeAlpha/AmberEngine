#!/usr/bin/env bash
set -e

ACTION="${1:--d}"
case "$ACTION" in
    Debug|debug|DEBUG) ACTION="-d" ;;
    Release|release|RELEASE) ACTION="-r" ;;
    Clean|clean|CLEAN) ACTION="-c" ;;
    -h|--help)
        echo "Usage: build.sh -p <project> | -l <project> | -d|-r [project] [-s <output-directory>]"
        echo "  -p  Create a project."
        echo "  -l  Build and launch the project's Level Editor."
        echo "  -d  Build and package Debug (default project: TheDepths)."
        echo "  -r  Build and package Release (default project: TheDepths)."
        echo "  -s  Set the package parent directory (default: project directory)."
        echo "  -c  Remove the toolchain build cache; keep project packages."
        exit 0
        ;;
esac

TOOLCHAIN_DIR="$(cd "$(dirname "$0")" && pwd)"
case "$ACTION" in
    -c)
        if [ "$#" -ne 1 ]; then
            echo "Invalid arguments. Run build.sh --help for usage." >&2
            exit 2
        fi
        cmake -E rm -rf "$TOOLCHAIN_DIR/build"
        echo "Removed toolchain build cache. Project packages were kept."
        ;;
    -p|-l)
        if [ "$#" -ne 2 ] || [ -z "$2" ]; then
            echo "Invalid arguments. Run build.sh --help for usage." >&2
            exit 2
        fi
        exec cmake "-DAMBER_ACTION=$ACTION" "-DAMBER_PROJECT=$2" -P "$TOOLCHAIN_DIR/cmake/AmberProject.cmake"
        ;;
    -d|-r)
        if [ "${2:-}" = "-s" ]; then
            if [ "$#" -gt 3 ]; then
                echo "Invalid arguments. Run build.sh --help for usage." >&2
                exit 2
            fi
            exec cmake "-DAMBER_ACTION=$ACTION" "-DAMBER_PROJECT=TheDepths" "-DAMBER_OUTPUT_DIR=${3:-}" -P "$TOOLCHAIN_DIR/cmake/AmberProject.cmake"
        fi
        PROJECT="${2:-TheDepths}"
        if [ "$#" -le 2 ]; then
            exec cmake "-DAMBER_ACTION=$ACTION" "-DAMBER_PROJECT=$PROJECT" -P "$TOOLCHAIN_DIR/cmake/AmberProject.cmake"
        elif [ "$#" -le 4 ] && [ "$3" = "-s" ]; then
            exec cmake "-DAMBER_ACTION=$ACTION" "-DAMBER_PROJECT=$PROJECT" "-DAMBER_OUTPUT_DIR=${4:-}" -P "$TOOLCHAIN_DIR/cmake/AmberProject.cmake"
        fi
        echo "Invalid arguments. Run build.sh --help for usage." >&2
        exit 2
        ;;
    *)
        echo "Invalid arguments. Run build.sh --help for usage." >&2
        exit 2
        ;;
esac
