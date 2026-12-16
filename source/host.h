#ifndef BATHROOM_HOST_H
#define BATHROOM_HOST_H

#include "needs.h"

/* C bindings for the common ViceHook / Kerosene plugin surface.
   All of these calls are made on a ViceHook script fiber except registration. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define VH __declspec(dllimport)
#else
#define VH
typedef void *HMODULE;
typedef unsigned int DWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef int BOOL;
#endif
typedef void (*KeyboardFn)(DWORD,WORD,BYTE,BOOL,BOOL,BOOL,BOOL);
VH void scriptRegister(HMODULE module,void (*run)(void));
VH void scriptUnregister(HMODULE module);
VH void scriptWait(DWORD ms);
VH void keyboardHandlerRegister(KeyboardFn fn);
VH void keyboardHandlerUnregister(KeyboardFn fn);
VH uint32_t getGameVersion(void);
VH BOOL nativeExists(uint64_t id);
VH void nativeInit(uint64_t id);
VH void nativePush64(uint64_t value);
VH uint64_t *nativeCall(void);
VH void drawRect(float x,float y,float w,float h,uint32_t color);
VH void drawText(const char *label,float x,float y,float size,uint32_t color,int align);
VH int createTexture(const char *utf8Path);
VH void drawImage(int texture,float x,float y,float w,float h,float opacity);
VH void showNotification(const char *text);
VH void logLine(const char *text);

bool load_files(Needs *s);
bool save_files(const Needs *s);
void render(const Needs *s, uint64_t wall_ms, bool menu_open);
void needs_keyboard(DWORD key,WORD repeat,BYTE scan,BOOL ext,BOOL alt,BOOL was,BOOL up);
void needs_script(void);
bool plugin_start(void);
void plugin_update(uint64_t wall_ms);
#endif
