#include "parakeet_capi.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "Usage: %s model.gguf audio.wav\n", argv[0]); return 1; }
    fprintf(stderr, "Loading: %s\n", argv[1]);
    parakeet_ctx* ctx = parakeet_capi_load(argv[1]);
    if (!ctx) { fprintf(stderr, "FAIL: load\n"); return 1; }
    fprintf(stderr, "ABI: %d\n", parakeet_capi_abi_version());
    fprintf(stderr, "Transcribing: %s\n", argv[2]);
    char* text = parakeet_capi_transcribe_path(ctx, argv[2], 0);
    if (!text) { fprintf(stderr, "FAIL: %s\n", parakeet_capi_last_error(ctx)); return 1; }
    fprintf(stdout, "%s\n", text);
    parakeet_capi_free_string(text);
    parakeet_capi_free(ctx);
    return 0;
}
