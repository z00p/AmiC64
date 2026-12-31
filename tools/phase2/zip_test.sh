#!/bin/bash
# zip_test.sh: games in .zip files (src/amic64/amic64_zip.c) on the PC, with the memory checks on
H="$(dirname "$(realpath "$0")")"; T=$(mktemp -d); Z=${ZLIB_SRC:+-I$ZLIB_SRC $ZLIB_SRC/*.c}
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover -I "$H/../../src/amic64" -o $T/zip_test "$H/zip_test.c" "$H/../../src/amic64/amic64_zip.c" ${Z:--lz} || exit 2
python3 -I "$H/zip_test.py" $T/zip_test; r=$?; rm -rf $T; exit $r
