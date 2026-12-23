#!/bin/sh
# Laedt die Testabhaengigkeiten nach tests/.work (nicht im Repo) und baut den Gateway-Kern fuer den PC.
set -e
cd "$(dirname "$0")"
mkdir -p .work
if [ ! -x .work/OpenCCU-Base/bin/x86_64-linux-gnu/rfd ]; then
  rm -rf .work/OpenCCU-Base
  git clone -q --depth 1 --filter=blob:none --no-checkout https://github.com/OpenCCU/OpenCCU-Base.git .work/OpenCCU-Base
  git -C .work/OpenCCU-Base sparse-checkout set --no-cone '/bin/x86_64-linux-gnu/rfd' '/lib/x86_64-linux-gnu/' \
    '/firmware/rftypes/' '/firmware/HM-MOD-UART/' '/src/rfd/' '/src/libUnifiedLanComm/'
  git -C .work/OpenCCU-Base checkout -q
  chmod +x .work/OpenCCU-Base/bin/x86_64-linux-gnu/rfd
fi
python3 eq3tobin.py .work/OpenCCU-Base/firmware/HM-MOD-UART/coprocessor_update.eq3 .work/fw.bin
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Wall -Wextra host_main.cpp \
  ../components/hm_lan_gateway/gateway_core.cpp -o .work/gw_host
echo "Fertig."
