// Watch Lua console. Install Lua sources using install_lua.py before compiling.
extern "C" {
#include "src/lua/lua.h"
#include "src/lua/lauxlib.h"
#include "src/lua/lualib.h"
}
#include <LittleFS.h>
#include <esp_system.h>

static lua_State *watchVM = nullptr;
static String watchLines[24];
static int watchCount = 0, watchScroll = 0;
static String watchHistory[12];
static int watchHistCount = 0, watchHistPos = 0;
static String watchInput, watchPending;
static bool watchGraphics = false, watchFS = false;
static unsigned long watchStart;
static size_t watchAllocated = 0;
static int watchKey() {
  int keys[] = { btn1, btn2, btn3, btn4, btn5, btn6, btn7, btn8 };
  for (int i = 0; i < 8; i++)
    if (button_is_pressed(keys[i])) return i + 1;
  return 0;
}
static void watchRelease() {
  while (watchKey()) delay(10);
}
static void watchLog(const String &s) {
  Serial.println(s);
  String line;
  for (unsigned int i = 0; i <= s.length(); i++) {
    char c = i < s.length() ? s[i] : '\n';
    if (c == '\n' || line.length() == 26) {
      if (watchCount == 24) {
        for (int j = 1; j < 24; j++) watchLines[j - 1] = watchLines[j];
        watchCount--;
      }
      watchLines[watchCount++] = line;
      line = "";
      if (c == '\n') continue;
    }
    if (c != '\r') line += c;
  }
  watchScroll = 0;
}
static void *watchAlloc(void *, void *p, size_t old, size_t n) {
  if (!p) old = 0;
  if (!n) {
    free(p);
    watchAllocated -= old;
    return nullptr;
  }
  if (n > old && (n - old > 65536 || watchAllocated > 65536 - (n - old))) return nullptr;
  void *q = realloc(p, n);
  if (q) watchAllocated = watchAllocated - old + n;
  return q;
}
static void watchHook(lua_State *L, lua_Debug *) {
  if (watchKey() == 8 || millis() - watchStart > 10000) luaL_error(L, "execution interrupted (Back or 10s limit)");
  delay(1);
}
static int watchPrint(lua_State *L) {
  String s;
  int n = lua_gettop(L);
  for (int i = 1; i <= n; i++) {
    size_t len;
    const char *p = luaL_tolstring(L, i, &len);
    if (i > 1) s += ' ';
    for (size_t j = 0; j < len && s.length() < 1024; j++) s += p[j];
    lua_pop(L, 1);
  }
  watchLog(s);
  return 0;
}
static int watchButton(lua_State *L) {
  lua_pushinteger(L, watchKey());
  return 1;
}
static int watchMillis(lua_State *L) {
  lua_pushinteger(L, millis());
  return 1;
}
static int watchSleep(lua_State *L) {
  long ms = luaL_checkinteger(L, 1);
  if (ms < 0 || ms > 5000) return luaL_error(L, "delay must be 0..5000 ms");
  unsigned long start = millis();
  while (millis() - start < (unsigned long)ms) {
    if (watchKey() == 8 || millis() - watchStart > 10000) return luaL_error(L, "interrupted");
    delay(5);
  }
  return 0;
}
static int watchClear(lua_State *L) {
  display.fillScreen((uint16_t)luaL_optinteger(L, 1, colourBG));
  watchGraphics = true;
  return 0;
}
static int watchText(lua_State *L) {
  int x = luaL_checkinteger(L, 1), y = luaL_checkinteger(L, 2);
  const char *s = luaL_checkstring(L, 3);
  display.setCursor(x, y);
  display.setTextSize(1);
  display.setTextColor((uint16_t)luaL_optinteger(L, 4, colourTEXT));
  display.print(s);
  watchGraphics = true;
  return 0;
}
static int watchPixel(lua_State *L) {
  display.drawPixel(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2), (uint16_t)luaL_checkinteger(L, 3));
  watchGraphics = true;
  return 0;
}
static int watchLine(lua_State *L) {
  display.drawLine(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2), luaL_checkinteger(L, 3), luaL_checkinteger(L, 4), (uint16_t)luaL_checkinteger(L, 5));
  watchGraphics = true;
  return 0;
}
static int watchShow(lua_State *) {
  display.display();
  watchGraphics = true;
  return 0;
}
static int watchRGB(lua_State *L) {
  int r = luaL_checkinteger(L, 1), g = luaL_checkinteger(L, 2), b = luaL_checkinteger(L, 3);
  lua_pushinteger(L, display.color565(constrain(b, 0, 255), constrain(g, 0, 255), constrain(r, 0, 255)));
  return 1;
}
static int watchPin(lua_State *L) {
  int p = luaL_checkinteger(L, 1);
  if (p != 1 && p != 3) return luaL_error(L, "pin not permitted");
  return p;
}
static int watchMode(lua_State *L) {
  int p = watchPin(L);
  const char *m = luaL_checkstring(L, 2);
  if (!strcmp(m, "in")) pinMode(p, INPUT);
  else if (!strcmp(m, "out")) pinMode(p, OUTPUT);
  else if (!strcmp(m, "pullup")) pinMode(p, INPUT_PULLUP);
  else return luaL_error(L, "mode: in/out/pullup");
  return 0;
}
static int watchRead(lua_State *L) {
  lua_pushinteger(L, digitalRead(watchPin(L)));
  return 1;
}
static int watchWrite(lua_State *L) {
  int p = watchPin(L);
  digitalWrite(p, luaL_checkinteger(L, 2) ? HIGH : LOW);
  return 0;
}
static int watchAnalog(lua_State *L) {
  int p = watchPin(L);
  lua_pushinteger(L, analogRead(p));
  return 1;
}
static String watchPath(lua_State *L) {
  const char *s = luaL_checkstring(L, 1);
  String p(s);
  if (!p.length() || p.length() > 40 || p.indexOf('/') >= 0 || p.indexOf("..") >= 0) luaL_error(L, "invalid filename");
  return "/shell_" + p;
}
static int watchSave(lua_State *L) {
  String p = watchPath(L);
  size_t n;
  const char *s = luaL_checklstring(L, 2, &n);
  if (!watchFS || n > 16384) return luaL_error(L, "storage unavailable or file too large");
  File f = LittleFS.open(p, "w");
  if (!f) return luaL_error(L, "open failed");
  size_t w = f.write((const uint8_t *)s, n);
  f.close();
  if (w != n) return luaL_error(L, "write failed");
  return 0;
}
static int watchLoad(lua_State *L) {
  String p = watchPath(L);
  if (!watchFS) return luaL_error(L, "storage unavailable");
  File f = LittleFS.open(p, "r");
  if (!f) return luaL_error(L, "open failed");
  if (f.size() > 16384) {
    f.close();
    return luaL_error(L, "file too large");
  }
  String s = f.readString();
  f.close();
  lua_pushlstring(L, s.c_str(), s.length());
  return 1;
}
static int watchFiles(lua_State *L) {
  lua_newtable(L);
  if (!watchFS) return 1;
  File root = LittleFS.open("/");
  int i = 1;
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    String n = f.name();
    if (n.startsWith("/")) n.remove(0, 1);
    if (n.startsWith("shell_")) {
      lua_pushstring(L, n.substring(6).c_str());
      lua_rawseti(L, -2, i++);
    }
    f.close();
  }
  root.close();
  return 1;
}
static int watchDelete(lua_State *L) {
  String p = watchPath(L);
  lua_pushboolean(L, watchFS && LittleFS.remove(p));
  return 1;
}
static int watchWifi(lua_State *L) {
  lua_pushboolean(L, WiFi.status() == WL_CONNECTED);
  lua_pushstring(L, WiFi.localIP().toString().c_str());
  return 2;
}
static int watchHeap(lua_State *L) {
  lua_pushinteger(L, ESP.getFreeHeap());
  return 1;
}
static void watchInit() {
  watchVM = lua_newstate(watchAlloc, nullptr);
  if (!watchVM) return;
  lua_State *L = watchVM;
  const luaL_Reg libs[] = { { "_G", luaopen_base }, { "table", luaopen_table }, { "string", luaopen_string }, { "math", luaopen_math }, { "utf8", luaopen_utf8 }, { "coroutine", luaopen_coroutine }, { nullptr, nullptr } };
  for (int i = 0; libs[i].name; i++) {
    luaL_requiref(L, libs[i].name, libs[i].func, 1);
    lua_pop(L, 1);
  }
  lua_pushnil(L);
  lua_setglobal(L, "dofile");
  lua_pushnil(L);
  lua_setglobal(L, "loadfile");
  lua_pushcfunction(L, watchPrint);
  lua_setglobal(L, "print");
  const luaL_Reg api[] = { { "button", watchButton }, { "millis", watchMillis }, { "sleep", watchSleep }, { "clear", watchClear }, { "text", watchText }, { "pixel", watchPixel }, { "line", watchLine }, { "show", watchShow }, { "rgb", watchRGB }, { "mode", watchMode }, { "read", watchRead }, { "write", watchWrite }, { "analog", watchAnalog }, { "save", watchSave }, { "load", watchLoad }, { "files", watchFiles }, { "delete", watchDelete }, { "wifi", watchWifi }, { "heap", watchHeap }, { nullptr, nullptr } };
  luaL_newlib(L, api);
  lua_setglobal(L, "watch");
  luaL_dostring(L, "function run(name) return assert(load(watch.load(name),name,'t'))() end");
  watchFS = LittleFS.begin(false);
}
static void watchExecute(String s) {
  if (!s.length()) return;
  if (s == ":cancel") {
    watchPending = "";
    return;
  }
  if (s == ":help") {
    watchLog("Lua 5.4; watch API\n:cancel clears block\n:reset clears VM\nrun('file.lua')");
    return;
  }
  if (s == ":reset") {
    if (watchVM) lua_close(watchVM);
    watchVM = nullptr;
    watchPending = "";
    watchInit();
    watchLog("VM reset");
    return;
  }
  if (!watchVM) {
    watchLog("VM unavailable");
    return;
  }
  if (watchHistCount == 12) {
    for (int i = 1; i < 12; i++) watchHistory[i - 1] = watchHistory[i];
    watchHistCount--;
  }
  watchHistory[watchHistCount++] = s;
  watchHistPos = watchHistCount;
  lua_State *L = watchVM;
  lua_settop(L, 0);
  String code = watchPending.length() ? watchPending + "\n" + s : s;
  if (code.length() > 8192) {
    watchPending = "";
    watchLog("source too long");
    return;
  }
  int rc = LUA_ERRSYNTAX;
  if (!watchPending.length()) {
    String expr = "return " + code;
    rc = luaL_loadbufferx(L, expr.c_str(), expr.length(), "console", "t");
    if (rc) lua_pop(L, 1);
  }
  if (rc) rc = luaL_loadbufferx(L, code.c_str(), code.length(), "console", "t");
  if (rc) {
    const char *e = lua_tostring(L, -1);
    if (rc == LUA_ERRSYNTAX && e && strstr(e, "<eof>")) {
      watchPending = code;
      watchLog("... continuation");
    } else {
      watchPending = "";
      watchLog(e ? e : "compile error");
    }
    lua_settop(L, 0);
    return;
  }
  watchPending = "";
  watchStart = millis();
  lua_sethook(L, watchHook, LUA_MASKCOUNT, 10000);
  rc = lua_pcall(L, 0, LUA_MULTRET, 0);
  lua_sethook(L, nullptr, 0, 0);
  if (rc) {
    const char *e = lua_tostring(L, -1);
    watchLog(e ? e : "runtime error");
  } else if (lua_gettop(L)) {
    int n = lua_gettop(L);
    lua_pushcfunction(L, watchPrint);
    lua_insert(L, 1);
    if (lua_pcall(L, n, 0, 0)) watchLog("result display error");
  }
  lua_settop(L, 0);
}
static void watchDraw(bool edit, int ch) {
  display.fillScreen(colourBG);
  display.setTextSize(1);
  display.setTextColor(colourTEXT);
  display.setCursor(0, 0);
  display.print(edit ? "LUA EDIT" : watchPending.length() ? "LUA ..."
                                                          : "LUA 5.4");
  if (edit) {
    display.setCursor(0, 14);
    display.print(watchInput.substring(watchInput.length() > 52 ? watchInput.length() - 52 : 0));
    display.setCursor(0, 38);
    display.print("Char: ");
    display.print((char)ch);
    display.setCursor(0, 56);
    display.print("1- 2+ 3 space 4 insert");
    display.setCursor(0, 68);
    display.print("5 del 6+10 7 esc 8 OK");
  } else {
    int end = max(0, watchCount - watchScroll), start = max(0, end - 4);
    for (int i = start; i < end; i++) {
      display.setCursor(0, 12 + (i - start) * 9);
      display.print(watchLines[i]);
    }
    display.setCursor(0, 49);
    display.print("> " + watchInput.substring(watchInput.length() > 24 ? watchInput.length() - 24 : 0));
    display.setCursor(0, 59);
    display.print("1/5 scroll 2/3 hist");
    display.setCursor(0, 70);
    display.print("4 run 6 edit 7 clr 8 exit");
  }
  display.display();
}
static void watchEdit() {
  String original = watchInput;
  int ch = 'a';
  watchRelease();
  while (true) {
    watchDraw(true, ch);
    int k = watchKey();
    if (k) {
      watchRelease();
      switch (k) {
        case 1: ch = 32 + (ch - 32 + 94) % 95; break;
        case 2: ch = 32 + (ch - 32 + 1) % 95; break;
        case 3:
          if (watchInput.length() < 512) watchInput += ' ';
          break;
        case 4:
          if (watchInput.length() < 512) watchInput += (char)ch;
          break;
        case 5:
          if (watchInput.length()) watchInput.remove(watchInput.length() - 1);
          break;
        case 6: ch = 32 + (ch - 32 + 10) % 95; break;
        case 7: watchInput = original; return;
        case 8: return;
      }
    }
    delay(30);
  }
}
void shell() {
  if (!watchVM) watchInit();
  watchLog("Lua console; :help");
  watchRelease();
  String serialLine;
  bool lastCR = false;
  while (true) {
    while (Serial.available()) {
      char c = Serial.read();
      if (c == '\r' || c == '\n') {
        if (c == '\n' && lastCR) {
          lastCR = false;
          continue;
        }
        lastCR = c == '\r';
        watchExecute(serialLine);
        serialLine = "";
        Serial.print(watchPending.length() ? "... " : "> ");
      } else {
        lastCR = false;
        if (c == 8 || c == 127) {
          if (serialLine.length()) serialLine.remove(serialLine.length() - 1);
        } else if (c == 3) {
          serialLine = "";
          watchPending = "";
        } else if (serialLine.length() < 8192) serialLine += c;
      }
    }
    if (!watchGraphics) watchDraw(false, 0);
    int k = watchKey();
    if (k) {
      watchRelease();
      if (watchGraphics) {
        watchGraphics = false;
        continue;
      }
      if (k == 8) return;
      if (k == 1) watchScroll = min(max(0, watchCount - 1), watchScroll + 1);
      if (k == 5) watchScroll = max(0, watchScroll - 1);
      if (k == 2 && watchHistPos > 0) watchInput = watchHistory[--watchHistPos];
      if (k == 3 && watchHistPos < watchHistCount) {
        watchHistPos++;
        watchInput = watchHistPos == watchHistCount ? String("") : watchHistory[watchHistPos];
      }
      if (k == 4) {
        watchExecute(watchInput);
        watchInput = "";
      }
      if (k == 6) watchEdit();
      if (k == 7) watchInput = "";
    }
    delay(30);
  }
}
