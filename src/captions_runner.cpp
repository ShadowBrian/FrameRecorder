// FrameRecorder Captions Runner — parakeet streaming ASR
//
// Microphone -> arecord -> PCM -> parakeet streaming -> caption text
// Updates ~/.frame_recorder_state caption_text= field so the VR overlay
// displays it immediately. The overlay polls this file at ~30fps.
//
// Usage: frame_recorder_captions [model_path.gguf]
//   Default: models/parakeet-120m-f16.gguf

#include "parakeet_capi.h"

#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <unistd.h>
#include <sys/wait.h>

static parakeet_ctx*    gCtx    = nullptr;
static parakeet_stream* gStream = nullptr;
static volatile bool    gRunning = true;

static void sigHandler(int) { gRunning = false; }

static std::string stateFilePath() {
    return std::string(getenv("HOME")) + "/.frame_recorder_captions";
}

// Update the entire captions file with the accumulated transcript
static void writeCaptionFile(const std::string& text) {
    std::string path = stateFilePath();
    std::ofstream out(path);
    if (out.is_open())
        out << text;
}

int main(int argc, char** argv) {
    const char* modelPath = (argc > 1) ? argv[1] : "models/parakeet-120m-f16.gguf";

    signal(SIGINT,  sigHandler);
    signal(SIGTERM, sigHandler);

    fprintf(stderr, "[Captions] Loading model: %s\n", modelPath);
    gCtx = parakeet_capi_load(modelPath);
    if (!gCtx) {
        fprintf(stderr, "[Captions] Failed to load model: %s\n",
                parakeet_capi_last_error(gCtx));
        return 1;
    }

    gStream = parakeet_capi_stream_begin(gCtx);
    if (!gStream) {
        fprintf(stderr, "[Captions] Stream init failed: %s\n",
                parakeet_capi_last_error(gCtx));
        parakeet_capi_free(gCtx);
        return 1;
    }

    // Launch arecord to capture mic at 16kHz mono S16_LE
    int pipefd[2];
    if (pipe(pipefd) < 0) {
        fprintf(stderr, "[Captions] pipe() failed\n");
        parakeet_capi_stream_free(gStream);
        parakeet_capi_free(gCtx);
        return 1;
    }

    pid_t arecordPid = fork();
    if (arecordPid < 0) {
        fprintf(stderr, "[Captions] fork() failed\n");
        close(pipefd[0]); close(pipefd[1]);
        parakeet_capi_stream_free(gStream);
        parakeet_capi_free(gCtx);
        return 1;
    }
    if (arecordPid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execlp("arecord", "arecord",
               "-D", "default",
               "-f", "S16_LE",
               "-r", "16000",
               "-c", "1",
               "--buffer-size=4096",
               (char*)nullptr);
        _exit(127);
    }
    close(pipefd[1]);

    // Clear captions on start
    writeCaptionFile("");
    fprintf(stderr, "[Captions] arecord started, entering main loop\n");

    // Accumulate sentences; each complete sentence (EOU) gets a period and newline
    std::string fullTranscript;
    std::string currentSentence;
    int chunkCount = 0;

    constexpr int kChunkSamples = 1280; // 80ms at 16kHz
    std::vector<float> buffer(kChunkSamples);

    while (gRunning) {
        int16_t rawBuf[kChunkSamples];
        ssize_t totalRead = 0;
        while (totalRead < (ssize_t)(kChunkSamples * 2)) {
            ssize_t n = read(pipefd[0],
                             (char*)rawBuf + totalRead,
                             kChunkSamples * 2 - totalRead);
            if (n <= 0) { gRunning = false; break; }
            totalRead += n;
        }
        if (!gRunning) break;

        int samples = (int)(totalRead / 2);
        for (int i = 0; i < samples; i++)
            buffer[i] = rawBuf[i] / 32768.0f;

        int eouMask = 0;
        char* text = parakeet_capi_stream_feed(gStream, buffer.data(),
                                                samples, &eouMask);
        if (chunkCount == 0)
            fprintf(stderr, "[Captions] First chunk fed (%d samples), text=%s\n",
                    samples, text ? text : "NULL");

        // Accumulate incremental text into the current sentence
        if (text && text[0]) {
            fprintf(stderr, "[Captions] New text: %s\n", text);
            const char* frag = text;
            while (*frag == ' ') frag++;
            if (!currentSentence.empty()) currentSentence += ' ';
            currentSentence += frag;
            // Show running sentence immediately (overlay polls this file)
            writeCaptionFile(fullTranscript +
                (fullTranscript.empty() ? "" : "\n") + currentSentence);
        }
        if (text) parakeet_capi_free_string(text);

        // On EOU the sentence is complete — finalize with a period
        if (eouMask & PARAKEET_EVENT_EOU) {
            fprintf(stderr, "[Captions] <EOU> — sentence complete\n");
            if (!currentSentence.empty()) {
                currentSentence += '.';
                if (!fullTranscript.empty()) fullTranscript += '\n';
                fullTranscript += currentSentence;
                currentSentence.clear();
                writeCaptionFile(fullTranscript);
            }
        }

        chunkCount++;
        if (chunkCount % 50 == 0)
            fprintf(stderr, "[Captions] %d chunks processed\n", chunkCount);

        int status;
        if (waitpid(arecordPid, &status, WNOHANG) == arecordPid)
            gRunning = false;
    }

    // Finalize: flush remaining buffered audio
    char* finalText = parakeet_capi_stream_finalize(gStream);
    if (finalText && finalText[0]) {
        fprintf(stderr, "[Captions] Final text: %s\n", finalText);
        const char* frag = finalText;
        while (*frag == ' ') frag++;
        if (*frag) {
            if (!currentSentence.empty()) currentSentence += ' ';
            currentSentence += frag;
        }
    }
    if (finalText) parakeet_capi_free_string(finalText);

    // Finalize any partial sentence
    if (!currentSentence.empty()) {
        currentSentence += '.';
        if (!fullTranscript.empty()) fullTranscript += '\n';
        fullTranscript += currentSentence;
        currentSentence.clear();
        writeCaptionFile(fullTranscript);
    }

    kill(arecordPid, SIGTERM);
    waitpid(arecordPid, nullptr, 0);
    close(pipefd[0]);
    parakeet_capi_stream_free(gStream);
    parakeet_capi_free(gCtx);

    // Clear captions on exit
    writeCaptionFile("");

    return 0;
}
