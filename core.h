#pragma once
#include <string>
enum { R_OK_, R_SCAN, R_PASSWORD, R_OPEN, R_WRITE, R_CANCEL };
struct Result { int code=R_OK_, pages=0, scanned=0, failed=0, tables=0; bool garbled=false; };
typedef bool (*ProgressFn)(void *arg, int done, int total); // false = cancel
// paths are UTF-8
Result pdf_to_markdown(const char *pdf, std::string &out, ProgressFn fn, void *arg);
