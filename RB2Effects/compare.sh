#!/bin/bash
# Checks the readers in Xv2Pack against the real RB2Effects.dll on generated files. Needs dotnet, wine and MinGW.
# Usage: compare.sh PATH/RB2Effects.dll      (builds in a temporary folder, which stays when something differs)
set -eu
here=$(cd "$(dirname "$0")" && pwd); dll=$(realpath "$1"); work=$(mktemp -d)
cp "$here"/Xv2Pack/*.cs "$here"/Xv2Pack/*.csproj "$work"
dotnet build "$work" -c Release -o "$work/out" --nologo -v q
x86_64-w64-mingw32-g++ -std=c++20 -static -I"$here" "$here/compare_with_dll.cpp" -o "$work/compare.exe"
# .NET would join multiply and add into one step on newer processors, which changes the last digit. The DLL does not.
mine() { DOTNET_EnableAVX2=0 dotnet "$work/out/Xv2Pack.dll" "$@"; }
theirs() { timeout 1200 wine "$work/compare.exe" "Z:$dll" "${@/#/Z:}" 2>/dev/null | tr -d '\r'; }
export WINEDEBUG=-all
mine --make-tests "$work/files"
mine "$work"/files/*.xv2pack > "$work/mine"
theirs "$work"/files/*.xv2pack > "$work/dll"
for f in "$work"/files/*; do
    [[ $f == *.xv2pack ]] && continue
    mine "$f" >> "$work/mine"
    # A parser that throws ends the test program, so no "done" line means the DLL refused the file.
    out=$(theirs "$f") || true
    if [[ $out == *$'\ndone' ]]; then echo "${out%$'\ndone'}"; else echo "$(basename "$f"): rejected"; fi >> "$work/dll"
done
wineserver -w
for side in mine dll; do sed -E 's/: rejected.*/: rejected/; s/ +$//; s/-0\.000/0.000/g; s/-?NaN/nan/Ig' "$work/$side" > "$work/$side.txt"; done
echo "$(grep -vc '^  ' "$work/dll.txt") files, $(grep -c ': rejected' "$work/dll.txt") rejected, $(grep -c '^  ' "$work/dll.txt") value lines ($work)"
# The order of float additions can differ from the DLL's compiler, so a value may be off by one in the last printed digit, or by a millionth when it is large.
paste -d '\n' "$work/mine.txt" "$work/dll.txt" | awk '
    NR % 2 { mine = $0; next }
    mine == $0 { next }
    {
        n = split(mine, a, " "); same = n == split($0, b, " ")
        for (i = 1; same && i <= n; i++) if (a[i] != b[i]) same = a[i] ~ /^-?[0-9]+\.[0-9]{3}$/ && b[i] ~ /^-?[0-9]+\.[0-9]{3}$/ && (a[i] - b[i])^2 < 0.0011^2 + (1e-6 * a[i])^2
        if (same) { rounded++; next }
        if (++wrong <= 20) print "< " mine "\n> " $0
    }
    END { if (rounded) print rounded " lines differ in the last digit."; if (wrong) { print wrong " lines differ."; exit 1 } print "All match." }'
rm -rf "$work"
