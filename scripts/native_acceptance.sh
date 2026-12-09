#!/usr/bin/env bash
# Run the canonical OpenVMS acceptance build on VAXA for the current tree.
#
# Usage: scripts/native_acceptance.sh [base-ref] [logfile]
#   base-ref  Git ref to diff against for deploys (default: origin/main)
#   logfile   captured session log (default: /tmp/ovms_native_acceptance.log)
#
# Prerequisites: sibling vms-tooling checkout (../vms-tooling or $VMS_TOOLING)
# with credentials configured for the VAXA host.
#
# The script deploys files changed versus the base ref, makes a temporary
# local commit on VAXA (so git status fits the M234 test buffer), runs
# @BUILD in the wrapper below, verifies the success markers, resets the
# temporary commit, and removes its wrapper procedures.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BASE="${1:-origin/main}"
LOG="${2:-/tmp/ovms_native_acceptance.log}"
TOOLING="${VMS_TOOLING:-}"
if [ -z "$TOOLING" ]; then
    for candidate in "$ROOT/../vms-tooling" "$ROOT/../../vms-tooling" \
                     "$HOME/vms-tooling"; do
        if [ -d "$candidate" ]; then
            TOOLING="$candidate"
            break
        fi
    done
fi
REMOTE_ROOT="${VMS_REMOTE_ROOT:-SYS\$SYSDEVICE:[MIKE.OVMS_AGENT}"

fail() {
    echo "native acceptance FAILED: $*" >&2
    exit 1
}

[ -d "$TOOLING" ] || fail "vms-tooling not found at $TOOLING (set VMS_TOOLING)"
cd "$ROOT" || exit 1
git fetch origin >/dev/null 2>&1 || true

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# --- collect changed and deleted files versus the base ref -----------------
{
    git diff --name-only "$BASE" HEAD 2>/dev/null || true
    git diff --name-only 2>/dev/null || true
    git diff --name-only --cached 2>/dev/null || true
    git ls-files --others --exclude-standard 2>/dev/null || true
} | sort -u > "$WORK/changed.txt"

: > "$WORK/deleted.txt"
while IFS= read -r path; do
    [ -n "$path" ] || continue
    if [ ! -e "$path" ]; then
        echo "$path" >> "$WORK/deleted.txt"
    fi
done < "$WORK/changed.txt"

CHANGED_COUNT="$(grep -c . "$WORK/changed.txt" || true)"
echo "Deploying $CHANGED_COUNT changed file(s) versus $BASE to $REMOTE_ROOT"

# --- deploy ----------------------------------------------------------------
DEPLOY_OK=1
python3 - "$TOOLING" "$REMOTE_ROOT" "$ROOT" "$WORK/changed.txt" \
    "$WORK/deleted.txt" <<'PYEOF' || DEPLOY_OK=0
import os
import sys

tooling, remote_root, root, changed_path, deleted_path = sys.argv[1:6]
sys.path.insert(0, tooling)
import vms_ssh

cred = vms_ssh.load_credentials()


def remote_spec(rel):
    parts = rel.split("/")
    dirs = parts[:-1]
    name = parts[-1].upper()
    if dirs:
        return "%s.%s]%s" % (remote_root,
                             ".".join(d.upper() for d in dirs), name)
    return "%s]%s" % (remote_root, name)


with open(changed_path) as handle:
    changed = [line.strip() for line in handle if line.strip()]

remote_dirs = set()
for rel in changed:
    if rel.startswith(".github/"):
        continue
    parts = rel.split("/")[:-1]
    if parts:
        remote_dirs.add("%s.%s]" % (remote_root,
                                    ".".join(d.upper() for d in parts)))

for directory in sorted(remote_dirs):
    vms_ssh.run(cred, f"CREATE/DIRECTORY {directory}", timeout=120)

for rel in changed:
    if rel.startswith(".github/"):
        continue
    local = os.path.join(root, rel)
    if not os.path.isfile(local):
        continue
    out = vms_ssh.put(cred, local, remote_spec(rel), timeout=300)
    if not out.ok:
        print(f"upload failed: {rel}: {out.stderr.strip()[:160]}",
              file=sys.stderr)
        sys.exit(1)

with open(deleted_path) as handle:
    deleted = [line.strip() for line in handle
               if line.strip() and not line.strip().startswith(".github/")]

for start in range(0, len(deleted), 20):
    batch = deleted[start:start + 20]
    cmd = "DELETE " + ", ".join(remote_spec(p) + ";*" for p in batch)
    vms_ssh.run(cred, cmd, timeout=180)
PYEOF
[ "$DEPLOY_OK" = "1" ] || fail "deployment failed"

# --- wrapper procedures -----------------------------------------------------
cat > "$WORK/TEMPCOMMIT.COM" <<EOF
\$ SET NOON
\$ DEFINE GIT\$ROOT VAXA\$DKA0:[SYS0.SYSCOMMON.GIT.]
\$ SET DEFAULT $REMOTE_ROOT]
\$ git "add" "-A"
\$ git "commit" "-m" "TEMP_ACCEPTANCE_COMMIT"
\$ WRITE SYS\$OUTPUT "TEMPDONE"
\$ EXIT
EOF

cat > "$WORK/BUILDWRAP.COM" <<EOF
\$ SET NOON
\$ DEFINE GIT\$ROOT VAXA\$DKA0:[SYS0.SYSCOMMON.GIT.]
\$ @$REMOTE_ROOT]BUILD.COM
\$ WRITE SYS\$OUTPUT "BUILD_STATUS=", \$STATUS
\$ WRITE SYS\$OUTPUT "NATIVEDONE"
\$ EXIT
EOF

python3 - "$TOOLING" "$WORK/TEMPCOMMIT.COM" "$WORK/BUILDWRAP.COM" \
    "$REMOTE_ROOT" <<'PYEOF' || fail "wrapper upload failed"
import sys

sys.path.insert(0, sys.argv[1])
import vms_ssh

cred = vms_ssh.load_credentials()
for local, name in [(sys.argv[2], "TEMPCOMMIT.COM"),
                    (sys.argv[3], "BUILDWRAP.COM")]:
    out = vms_ssh.put(cred, local, f"{sys.argv[4]}]{name}", timeout=300)
    if not out.ok:
        sys.exit(1)
PYEOF

# --- capture current VAXA HEAD for the reset -------------------------------
cat > "$WORK/HEADPROBE.COM" <<EOF
\$ SET NOON
\$ DEFINE GIT\$ROOT VAXA\$DKA0:[SYS0.SYSCOMMON.GIT.]
\$ SET DEFAULT $REMOTE_ROOT]
\$ git "log" "-1" "--format=%H"
\$ WRITE SYS\$OUTPUT "HEADPROBEDONE"
\$ EXIT
EOF
python3 - "$TOOLING" "$WORK/HEADPROBE.COM" "$REMOTE_ROOT" <<'PYEOF' >/dev/null \
    || fail "head probe upload failed"
import sys

sys.path.insert(0, sys.argv[1])
import vms_ssh

cred = vms_ssh.load_credentials()
out = vms_ssh.put(cred, sys.argv[2], f"{sys.argv[3]}]HEADPROBE.COM",
                  timeout=300)
sys.exit(0 if out.ok else 1)
PYEOF

HEAD_SHA="$(
    cd "$TOOLING" && python3 vms_pty_run.py \
        "@$REMOTE_ROOT]HEADPROBE.COM" 120 2>/dev/null \
        | grep -Eo '[0-9a-f]{40}' | head -1 || true
)"
[ -n "$HEAD_SHA" ] || fail "could not resolve VAXA HEAD"

cat > "$WORK/RESETTEMP.COM" <<EOF
\$ SET NOON
\$ DEFINE GIT\$ROOT VAXA\$DKA0:[SYS0.SYSCOMMON.GIT.]
\$ SET DEFAULT $REMOTE_ROOT]
\$ git "reset" "$HEAD_SHA"
\$ WRITE SYS\$OUTPUT "RESETDONE"
\$ EXIT
EOF
python3 - "$TOOLING" "$WORK/RESETTEMP.COM" "$REMOTE_ROOT" <<'PYEOF' >/dev/null \
    || fail "reset upload failed"
import sys

sys.path.insert(0, sys.argv[1])
import vms_ssh

cred = vms_ssh.load_credentials()
out = vms_ssh.put(cred, sys.argv[2], f"{sys.argv[3]}]RESETTEMP.COM",
                  timeout=300)
sys.exit(0 if out.ok else 1)
PYEOF

cleanup_remote() {
    cd "$TOOLING" && python3 - "$REMOTE_ROOT" <<'PYEOF' >/dev/null 2>&1 || true
import sys

sys.path.insert(0, ".")
import vms_ssh

cred = vms_ssh.load_credentials()
root = sys.argv[1]
for name in ("TEMPCOMMIT.COM", "BUILDWRAP.COM", "RESETTEMP.COM",
             "HEADPROBE.COM"):
    vms_ssh.run(cred, f"DELETE {root}]{name};*", timeout=180)
PYEOF
}
trap 'cleanup_remote; rm -rf "$WORK"' EXIT


cat > "$WORK/run_pty.py" <<'PYEOF'
import os
import pty
import select
import sys
import time

tooling, remote_root, com_name, marker, outfile = sys.argv[1:6]
sys.path.insert(0, tooling)
from vms_credentials import load_credentials
from vms_ssh import OPTIONS, askpass_environment, target

cred = load_credentials()
env = askpass_environment()
argv = ["/usr/bin/ssh", "-tt", "-p", "22", *OPTIONS, target(cred)]

pid, fd = pty.fork()
if pid == 0:
    os.execvpe(argv[0], argv, env)

buf = b""


def read_until(needle, limit):
    global buf
    end = time.time() + limit
    while time.time() < end:
        ready, _, _ = select.select([fd], [], [], 1.0)
        if ready:
            try:
                data = os.read(fd, 4096)
            except OSError:
                break
            if not data:
                break
            buf += data
            if needle in buf:
                return True
    return False


read_until(b"$ ", 90)
os.write(fd, f"@{remote_root}]{com_name}\r".encode())
read_until(marker.encode(), 560)
os.write(fd, b"LOGOUT\r")
read_until(b"$ ", 20)
os.close(fd)
try:
    os.waitpid(pid, 0)
except ChildProcessError:
    pass

with open(outfile, "wb") as handle:
    handle.write(buf)
PYEOF

# --- temp commit, build, reset ---------------------------------------------
python3 "$WORK/run_pty.py" "$TOOLING" "$REMOTE_ROOT" \
    TEMPCOMMIT.COM TEMPDONE "$WORK/tempcommit.log" || true

python3 "$WORK/run_pty.py" "$TOOLING" "$REMOTE_ROOT" \
    BUILDWRAP.COM NATIVEDONE "$LOG" || true

python3 "$WORK/run_pty.py" "$TOOLING" "$REMOTE_ROOT" \
    RESETTEMP.COM RESETDONE "$WORK/reset.log" || true

for marker in "All regression tests passed." \
              "Build completed successfully." \
              "BUILD_STATUS=%X00000001" \
              "NATIVEDONE"; do
    grep -a -q -F "$marker" "$LOG" || fail "missing marker in log: $marker"
done

echo "native acceptance passed (log: $LOG)"
