#!/bin/bash
set -u

bundle=$1
shift
state=$(mktemp -d "${TMPDIR:-/tmp}/notepadsharp-editor-test.XXXXXXXX") || exit 1
cleanup() {
    if [[ ! -s "$state/result" && -s "$state/result.pid" ]]; then
        read -r pid < "$state/result.pid"
        if [[ "$pid" =~ ^[0-9]+$ ]]; then kill "$pid" 2>/dev/null || true; fi
    fi
    rm -rf "$state"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

# LaunchServices activates the real GUI application; open itself cannot report
# its exit status, so main writes the result only after complete test cleanup.
launch=(/usr/bin/open -n -W -a "$bundle" --stdout "$state/stdout" --stderr "$state/stderr"
    --env "NS_EDITOR_TEST_RESULT=$state/result")
if [[ $# -gt 0 ]]; then launch+=(--args "$@"); fi
"${launch[@]}"
opened=$?
[[ ! -f "$state/stdout" ]] || cat "$state/stdout"
[[ ! -f "$state/stderr" ]] || cat "$state/stderr" >&2
if [[ $opened -ne 0 ]]; then exit "$opened"; fi
if [[ ! -s "$state/result" ]]; then
    printf '%s\n' "The editor test application stopped before reporting its exit status." >&2
    exit 1
fi
read -r result < "$state/result"
if [[ ! "$result" =~ ^[0-9]+$ || "$result" -gt 255 ]]; then
    printf '%s\n' "The editor test application reported an invalid exit status." >&2
    exit 1
fi
exit "$result"
