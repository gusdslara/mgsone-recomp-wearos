/* chd2bin IN.chd OUT.bin: the app's own CHD conversion on the computer (./build-with-rom.sh). */
#include "../../android/wear/src/main/cpp/chd_convert.h"

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: chd2bin IN.chd OUT.bin\n");
        return 2;
    }
    const int rc = chd_to_bin(argv[1], argv[2], NULL, NULL);
    if (rc != 0) fprintf(stderr, "chd2bin: %s: not a readable raw CD image (code %d)\n", argv[1], rc);
    return rc != 0;
}
