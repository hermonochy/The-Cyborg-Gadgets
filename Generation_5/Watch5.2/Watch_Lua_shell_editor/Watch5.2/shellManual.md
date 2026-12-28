# Watch Lua shell (development build)

This replaces the old command interpreter with Lua 5.4.8, not Python. Other watch applications are unchanged. The old shell is archived as shell_legacy.txt (not compiled).

## Build
1. Extract the ZIP. Run `python install_lua.py` inside the Watch5.2 folder. Alternatively download the official Lua 5.4.8 tarball and pass its path to the script. Internet access is required for automatic download.
2. Open Watch5.2.ino in Arduino IDE with the original ESP32-C3 board settings and libraries. LittleFS is supplied by Arduino-ESP32. Select a partition scheme with enough application space and a LittleFS-compatible data partition. Back up existing data before changing partitions. Do not format automatically on mount failure.
3. Compile and upload. This integration has not been compiled or tested on hardware. Lua source download was blocked in the development environment, so the dependency is not bundled.

## REPL
Enter Shell from the existing menu. USB serial: 115200, LF or CRLF. Send a line to execute. Expressions print their results automatically. Incomplete blocks prompt for continuation. Globals persist until reset or power loss. Use `:cancel`, `:reset`, `:help`. Ctrl-C cancels pending serial input, not running code. BTN8 attempts to interrupt running Lua code.

```
2^10
x = 3.5
s = 'hello'
s:upper()
t = {5,2,8}
table.sort(t)
for i,v in ipairs(t) do print(i,v) end
person = {name='Ada', score=42}
person.name
function fib(n)
  if n < 2 then return n end
  return fib(n-1)+fib(n-2)
end
fib(10)
local ok, err = pcall(function() error('example') end); print(ok,err)
```

Lua tables cover list and dictionary use cases; indexes start at 1. Lua uses `nil`, `true`, `false`, `~=` and `end`. There are no Python comprehensions, Python packages or Python syntax. Standard base, math, string, table, utf8 and coroutine libraries are enabled; package, io, os and debug are not.

## Controls
Console:
```
1 scroll up    2 older cmd    3 newer cmd    4 run
5 scroll down  6 edit         7 clear input  8 exit
```
Editor:
```
1 prev char    2 next char   3 space       4 insert
5 backspace    6 jump +10    7 cancel      8 accept
```
All printable ASCII characters are available. Space appends a space without changing the selected character. Cancel restores the original input. Accept returns to console; Run executes. Graphics mode stays visible until a button is pressed.

## Device API
- `watch.button()` returns 0 or button number 1–8.
- `watch.millis()`, `watch.sleep(ms)` (0–5000), `watch.heap()`.
- `watch.clear([colour])`, `watch.text(x,y,text[,colour])`, `watch.pixel(x,y,colour)`, `watch.line(x1,y1,x2,y2,colour)`, `watch.show()`, `watch.rgb(r,g,b)`.
- `watch.mode(pin,'in'/'out'/'pullup')`, `watch.read(pin)`, `watch.write(pin,value)`, `watch.analog(pin)`. Only GPIO 1 and 3 are exposed as a conservative starting point; verify actual wiring before use.
- `watch.wifi()` returns connection status and local IP; no socket or HTTP library is included.
- `watch.save(name,text)`, `watch.load(name)`, `watch.files()`, `watch.delete(name)`, `run(name)`. Files are limited to 16 KiB and stored under a shell-specific prefix. Storage requires a successful LittleFS mount. Text files only.

```
watch.save('demo.lua', [[
watch.clear(0)
watch.text(5,5,'Hello',watch.rgb(255,255,255))
watch.line(0,20,159,79,watch.rgb(0,255,0))
watch.show()
]])
run('demo.lua')
```

## Limits and tests to perform
VM allocation capped at 64 KiB, source at 8 KiB, on-device input at 512 characters. A cooperative instruction hook attempts to stop long-running code after 10 seconds or BTN8; it is not a security sandbox or hard deadline (native calls, protected calls and coroutine behavior can affect interruption). Only run trusted code. Verify compilation, heap with Wi-Fi active, REPL arithmetic and multiline functions, button mapping, file persistence, graphics and return to other apps. Existing shell commands are not syntax-compatible. No desktop Python compatibility is claimed.
