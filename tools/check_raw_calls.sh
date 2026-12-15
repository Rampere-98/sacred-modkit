#!/usr/bin/env bash
# Legality gate (the player, 2026-11-14: nothing the agent does that a player could not do, and nothing without Act).
# Fails when a raw input/memory primitive shows up outside the files that are known to need it.
# To allow a new file, add it below AND say why in the commit: every such call is a hole in the Act gate.
set -u
cd "$(dirname "$0")/.."
fail=0
# pattern | allowed files (space separated, empty = nowhere)
check() {
  local pat="$1"; shift
  local allowed=" $* "
  while IFS=: read -r file line text; do
    [ -z "$file" ] && continue
    case "$allowed" in *" $file "*) continue;; esac
    echo "FORBIDDEN raw call outside its allowlist: $file:$line: $text"
    fail=1
  done < <(grep -rnP --include='*.cpp' --include='*.h' "$pat" src | grep -vP '^\S+:\d+:\s*//')
}
check '\b(SendInput|mouse_event|keybd_event|WriteProcessMemory|ReadProcessMemory|CreateRemoteThread|NtWriteVirtualMemory)\b'
check '\bPostMessage[AW]?\b' src/game/agent_save.cpp src/game/focus.cpp src/input/inject.cpp
check '(?<!ImGui::)\bSetCursorPos\b' src/game/focus.cpp
check '\bSetWindowsHookEx[AW]?\b' src/game/focus.cpp
check '\bVirtualProtect(Ex)?\b' src/patch.cpp src/game/granny_async.cpp
# SendMessage drives only the settings dialog's own controls.
while IFS=: read -r file line text; do
  case "$file" in src/ui/*) continue;; esac
  echo "FORBIDDEN SendMessage outside src/ui: $file:$line: $text"; fail=1
done < <(grep -rnP --include='*.cpp' --include='*.h' '\bSendMessage[AW]?\b' src | grep -vP '^\S+:\d+:\s*//')
if [ "$fail" -eq 0 ]; then echo "check_raw_calls: ok"; fi
exit "$fail"
