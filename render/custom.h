/* What the compiler has against a shader, in its own words, or NULL when it is fine. The caller frees it. SDL would only write it to the terminal.
   macOS keeps what was compiled, so making the real thing afterwards takes no time. */
#ifndef BLOOD_CUSTOM_H
#define BLOOD_CUSTOM_H
char *custom_wrong(const char *code);
#endif
