#!/bin/bash
# Falla si algun plugin se cuelga o se rompe al cerrar
bad=0; exe=$(find build -name "Cierre.exe" | head -1); export MSYS2_ARG_CONV_EXCL="fin"
for p in build/*_artefacts/Release/VST3/*.vst3; do
  for n in "" "" fin fin fin; do
    echo "== $p ($n)"; "$exe" "$(cygpath -w "$PWD/$p")" $n & pid=$!; ok=0
    for s in $(seq 1 40); do sleep 1; kill -0 $pid 2>/dev/null || { ok=1; break; }; done
    if [ $ok = 0 ]; then
      echo "*** COLGADO"; bad=1; cdb="/c/Program Files (x86)/Windows Kits/10/Debuggers/x64/cdb.exe"
      [ -f "$cdb" ] && MSYS_NO_PATHCONV=1 timeout 60 "$cdb" -pv -pn Cierre.exe -c "~*k 40; qd" | grep -vE "^\s*$" | tail -120
      taskkill //F //IM Cierre.exe; break
    else wait $pid; rc=$?; echo "salida $rc"; [ $rc = 0 ] || bad=1; fi
  done
done
exit $bad
