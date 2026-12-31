#!/usr/bin/env bash
# Only build and inspect local files.
set -eo pipefail
cd -P "$(dirname "$0")/.."
: "${IDF_PATH:?Load the ESP-IDF v6.1.1 environment first}"
if (( $# > 1 )) || [[ "${1-33866}" != 33866 ]]; then
    echo "Only Waveshare 33866 is supported" >&2; exit 2
fi
sku=33866
export IDF_TARGET=esp32s3 IDF_COMPONENT_MANAGER=0 IDF_COMPONENT_CHECK_NEW_VERSION=0 PYTHONDONTWRITEBYTECODE=1
idf.py --version
python tools/check_assets.py
dir="build-$sku"
idf.py -B "$dir" -D "BLUE_SKU=$sku" -D "SDKCONFIG=$PWD/$dir/sdkconfig" build
(
  cd "$dir"
  esptool --chip esp32s3 merge-bin -o "blue-$sku-0x0.bin" @flash_args
  esptool --chip esp32s3 image-info bootloader/bootloader.bin
  esptool --chip esp32s3 image-info "blue_$sku.bin"
  python "$IDF_PATH/components/partition_table/gen_esp32part.py" partition_table/partition-table.bin
)
python tools/verify.py "$sku" "$dir"
python tools/check_link.py "$sku" "$dir"
