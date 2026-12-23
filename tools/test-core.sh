#!/usr/bin/env bash
# Быстрая проверка переносимого ядра в Linux: сборка g++ и запуск тестов.
# Использование: tools/test-core.sh [фильтр]. Сборка для Windows — scripts/build.ps1.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${SK_CORE_BUILD:-${TMPDIR:-/tmp}/sk-core}"
mkdir -p "$out"
flags=(-std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -pthread)
newest_header="$(find "$root/src/core" "$root/tests" -name '*.h' -printf '%T@\n' | sort -rn | head -1)"
objects=(); jobs_list=()
while IFS= read -r src; do
  rel="${src#"$root"/}"; obj="$out/${rel//\//_}.o"; objects+=("$obj")
  if [[ ! -f "$obj" || "$src" -nt "$obj" ]] || (( $(echo "$newest_header > $(stat -c %Y "$obj" 2>/dev/null || echo 0)" | awk '{print ($1 > $3)}') )); then
    jobs_list+=("$src|$obj")
  fi
done < <(find "$root/src/core" "$root/tests/core" -name '*.cpp' | sort)
if ((${#jobs_list[@]})); then
  printf '%s\n' "${jobs_list[@]}" | xargs -P "$(nproc)" -I{} bash -c 'IFS="|" read -r s o <<<"{}"; g++ '"${flags[*]}"' -c "$s" -o "$o"'
fi
g++ "${flags[@]}" "${objects[@]}" -o "$out/core_tests"
"$out/core_tests" "$@"
