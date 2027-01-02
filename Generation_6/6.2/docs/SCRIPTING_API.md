# Commands for scripts

Generated from the firmware. [SCRIPTING.md](SCRIPTING.md) explains how scripts work.

`from watch import display, touch` makes modules available. A parameter with `=` may be left out. All of them can be given by name: `display.text("Hi", 10, 10, color="red")`. Names that begin with a dot belong to what other commands return.

## watch.app

The script as an application of the watch.

| Command | What it does |
|---|---|
| `run()` | Waits for buttons, timers and touches until app.exit() is called or the page is closed. A script that has made buttons or timers does this by itself at its end. |
| `exit()` | Ends app.run(). The script goes on after it. |
| `close()` | Ends the script and closes its page. |
| `launcher()` | Ends the script and goes to the watch face. |
| `open(name, path=None)` | Opens another application by its short name, such as "maths", "notepad" or "browser". The script stops unless it runs in the background. |
| `arguments()` | The texts the script was started with, as a list. |
| `name()` | The name of the script. |
| `save(key, value)` | Keeps a text, a number, True or False for the next run. Use json.dumps() for anything larger. |
| `load(key, default=None)` | What app.save() has kept, or default. |
| `background(on=True)` | Lets the script go on when its page is closed; it can then use timers, sounds and notifications, but not the screen. The watch does not sleep meanwhile. Asks for permission. |
| `ask(prompt="")` | The same as Python's input(): asks for a line of text. |

## watch.audio

Tones, music and the microphones.

| Command | What it does |
|---|---|
| `tone(frequency, milliseconds=200, level=0.5)` | Plays a tone and goes on at once. Level goes from 0 to 1. |
| `notify(sound="notification")` | Plays a sound of the system: notification, success, failure or tap. |
| `play(path)` | Plays a sound file with the music player. |
| `pause()` | Pauses the music player. |
| `resume()` | Goes on playing. |
| `stop()` | Stops the music player and any tone. |
| `is_playing()` | Whether the music player is playing. |
| `position()` | Seconds since the beginning of the music. |
| `volume(percent=None)` | Reads or sets the volume of music, from 0 to 100. |
| `listen(seconds=0.1)` | Listens and returns the sound as bytes: 22050 samples a second, 16 bits each. array.array("h", sound) makes numbers of it, and the dsp commands take it as it is. Asks for permission. |
| `record(seconds)` | Records into the folder of the recorder and returns the path of the file. Asks for permission. |

## watch.ble

Bluetooth Low Energy: devices nearby, and messages with another watch or gadget that is connected in the settings. Asks for permission.

| Command | What it does |
|---|---|
| `is_on()` | Whether Bluetooth is switched on. |
| `scan()` | Looks for devices for eight seconds. Returns a list of dictionaries with name, address and signal. |
| `is_linked()` | Whether another device is connected. |
| `send(message)` | Sends text or bytes to the connected device. |
| `on_message(function)` | Calls function(text) for every message that arrives. |

## watch.clock

Date, time and timers. Functions given to timers run while the script waits, in time.sleep(), display.show() or app.run().

| Command | What it does |
|---|---|
| `now()` | Local date and time as (year, month, day, hour, minute, second, weekday); 0 is Sunday. |
| `timestamp()` | Seconds since 1970 in UTC. |
| `is_set()` | Whether the clock has been set since the watch was built or ran out of power. |
| `text()` | The time as the watch shows it, such as 21:05 or 9:05 PM. |
| `date_text()` | The date in words, such as Sunday 27 December. |
| `ticks()` | Milliseconds since the watch started, for measuring. |
| `every(milliseconds, function)` | Calls function() again and again. Returns a number for cancel(). |
| `after(milliseconds, function)` | Calls function() once. Returns a number for cancel(). |
| `cancel(timer)` | Ends a timer. |

## watch.display

A picture of its own for the script, in pixels from the top left. Nothing is seen before show().

| Command | What it does |
|---|---|
| `width()` | Width of the picture. |
| `height()` | Height of the picture. |
| `show()` | Puts everything drawn so far on the screen, and runs functions that wait for events. |
| `clear(color=black)` | Fills the whole picture. |
| `pixel(x, y, color=white)` | Sets one pixel. |
| `get_pixel(x, y)` | The colour of a pixel as 0xRRGGBB. |
| `line(x0, y0, x1, y1, color=white, thickness=1)` | Draws a line. |
| `rect(x, y, width, height, color=white, thickness=1)` | Draws the outline of a rectangle. |
| `fill_rect(x, y, width, height, color=white, radius=0)` | Draws a filled rectangle, with round corners if a radius is given. |
| `circle(x, y, radius, color=white, thickness=1)` | Draws a circle around a point. |
| `fill_circle(x, y, radius, color=white)` | Draws a filled circle. |
| `polygon(points, color=white, thickness=1)` | Joins the points of a list such as [(10, 10), (50, 90), (90, 10)] to a closed shape. |
| `fill_polygon(points, color=white)` | Fills a shape given by its corners. |
| `text(content, x, y, color=white, size="medium", align="left")` | Writes text; y is its upper edge. Sizes: small, medium, large, huge, mono, digits, clock, icons. Align: left, center, right. |
| `text_width(content, size="medium")` | How wide a text would be. |
| `text_height(size="medium")` | The height of a line of text. |
| `load_image(source, width=0, height=0)` | Reads a JPEG, PNG, BMP, GIF or WebP picture from a file, or from bytes. With a size, large pictures are shrunk while they are read. |
| `image(image, x, y, width=0, height=0)` | Draws an image, scaled if a size is given. |
| `rgb(red, green, blue)` | Mixes a colour from parts between 0 and 255. |
| `mix(first, second, share)` | A colour between two others; share goes from 0 to 1. |
| `scale(pixels=1)` | Makes every pixel of the picture 1 to 4 screen pixels wide, which is quicker for games. Clears the picture. |
| `fullscreen(on=True)` | Hides the title and the status bar. The back button still works. |
| `orientation(name=None)` | Holds the picture "portrait" or "landscape"; None follows the watch again. |
| `on_resize(function)` | Calls function(width, height) when the screen turns. The picture is empty then. |

## watch.dsp

Fast signal processing. Samples are a list of numbers, or the bytes from audio.listen().

| Command | What it does |
|---|---|
| `level(samples)` | Loudness in decibels; 0 is the loudest possible sound. |
| `pitch(samples, lowest=40, highest=4000)` | The frequency of a single note in hertz, or None. Needs 2048 samples at 22050 a second. |
| `spectrum(samples)` | Strength of the frequencies in a sound, as a list. Uses the largest power of two of samples, up to 2048; entry n stands for n * rate / count hertz. |
| `smooth(samples, width=5)` | Averages every number with its neighbours. |
| `statistics(samples)` | Mean, deviation, smallest and largest of a list, as a tuple. |

## watch.files

Files and folders. Paths without a leading / start at the folder of the script. The Scripts folder is free to use; for others the script has to ask. Python's own open() works too.

| Command | What it does |
|---|---|
| `list(path=".")` | The names in a folder. Folders end with /. |
| `exists(path)` | Whether there is a file or folder. |
| `info(path)` | A dictionary with name, size, is_folder and modified (Unix time). |
| `read(path, binary=False)` | The whole content as text, or as bytes. Up to 1 MB; use open() for more. |
| `write(path, content)` | Replaces a file. The old content stays until the new one is complete. |
| `append(path, content)` | Adds to the end of a file. |
| `make_folder(path)` | Creates a folder. |
| `rename(path, name)` | Gives a file or folder another name in the same folder. |
| `move(source, target)` | Moves a file to another path. |
| `copy(source, target)` | Copies a file to another path. |
| `delete(path)` | Deletes a file. For a folder that is not empty the user is asked first. |
| `space(path=".")` | Free and total bytes of the storage a path is on, as (free, total). |
| `folder()` | The folder of the script. |

## watch.maths

The engine of the Maths application.

| Command | What it does |
|---|---|
| `evaluate(expression, x=0, y=0, degrees=True)` | Works out a text such as "2sin(30) + x^2". |
| `solve(equation, lowest=-10, highest=10)` | Solves an equation in x such as "x^2 = 2". Returns the solutions as a list. |
| `linear(matrix, values)` | Solves a system of linear equations given as a list of rows. |

## watch.motion

The motion sensor. It is switched on by the first command and off when the script ends.

| Command | What it does |
|---|---|
| `acceleration()` | Acceleration in g as (x, y, z). At rest it shows which way is up. |
| `rotation()` | Turning speed in degrees per second as (x, y, z). |
| `pitch()` | How far the top edge is raised, in degrees. |
| `roll()` | How far the watch is tilted to the right, in degrees. |
| `orientation()` | Which way the screen is turned: "portrait" or "landscape". |
| `is_moving()` | Whether the watch is being moved. |
| `on_motion(function, rate=20)` | Calls function(x, y, z) with the acceleration 1 to 50 times a second. None ends it. |
| `on_gesture(function)` | Calls function(name) with "shake" when the watch is shaken, or "raise" when the wrist is raised. |

## watch.net

Wi-Fi and the internet. The first request of a script asks for permission. The json module reads answers.

| Command | What it does |
|---|---|
| `is_connected()` | Whether the watch is on Wi-Fi, or rests its radio until a request needs it. |
| `info()` | A dictionary with the network's name, the address of the watch and the signal in dBm; None without a connection or while the radio rests. |
| `get(url, headers=None, timeout=15, binary=False)` | Fetches an address. Returns a dictionary with status, type and body. Certificates are checked. |
| `post(url, data, headers=None, timeout=15, binary=False)` | Sends text or bytes, or a dictionary as a form. |
| `download(url, path)` | Saves an address as a file and waits until it is complete. Large files go straight to the storage. |

## watch.system

The state of the watch.

| Command | What it does |
|---|---|
| `battery()` | Charge of the battery in percent, or None without a battery. |
| `is_charging()` | Whether the battery is being charged. |
| `memory()` | A dictionary in bytes: script_used, script_total, internal_free, external_free. |
| `flash()` | Flash memory as (used by the firmware, total) in bytes. |
| `cpu_mhz()` | Speed of the processor. |
| `uptime()` | Seconds since the watch started. |
| `version()` | Version of CyborgOS. |
| `brightness(percent=None)` | Reads or sets the brightness, from 5 to 100. A change ends with the script. |
| `vibrate(milliseconds=60)` | Vibrates. |
| `notify(title, text="")` | Leaves a notification. |
| `keep_awake(on=True)` | Keeps the screen on while the script is on it. |
| `sleep()` | Switches the screen off and lets the watch sleep. Asks for permission. |

## watch.touch

The finger on the script's picture. Functions given here run while the script waits, in time.sleep(), display.show() or app.run().

| Command | What it does |
|---|---|
| `is_down()` | Whether the screen is being touched. |
| `position()` | Where it was touched last, as (x, y). |
| `on_press(function)` | Calls function(x, y) when a finger comes down. None ends it. |
| `on_move(function)` | Calls function(x, y) while it moves. |
| `on_release(function)` | Calls function(x, y) when it is lifted. |
| `on_tap(function)` | Calls function(x, y) after a short touch in one place. |
| `on_swipe(function)` | Calls function(direction) after a quick stroke "left", "right", "up" or "down". |

## watch.ui

Buttons, texts and questions in the style of the watch. Widgets come one below the other unless a place such as (x, y) or (x, y, width, height) is given.

| Command | What it does |
|---|---|
| `title(text)` | Writes a title above the page. |
| `clear()` | Removes all widgets. |
| `label(text, size="medium", color=white, place=None, parent=None)` | Shows a text. Sizes: small, medium, large, huge, mono, digits. |
| `button(text, on_click=None, icon=None, place=None, parent=None)` | A button that calls on_click() when it is tapped. Icons have names such as play, pause, plus, minus, check, star, dice. |
| `row()` | A line for widgets side by side; give it to them as parent. |
| `toggle(text, value=False, on_change=None)` | A switch that calls on_change(value). |
| `slider(text, lowest=0, highest=100, value=0, on_change=None)` | A slider that calls on_change(value). |
| `bar(value=0, highest=100, place=None)` | A bar that shows how far something has come. Change it with value(). |
| `item(title, detail="", on_click=None, icon=None)` | A row of a list or menu. |
| `joystick(x, y, size=140, on_change=None)` | A round pad for the thumb. Calls on_change(x, y) with values from -1 to 1; both are 0 when it is let go. |
| `toast(text)` | Shows a short message that goes away by itself. |
| `message(title, text="")` | Shows a message and waits until it has been read. |
| `confirm(title, text="")` | Asks a question. True for yes. |
| `choose(title, options)` | Lets the user pick from a list of texts. Returns the position, or None. |
| `ask(title, initial="", hint="")` | Opens the keyboard. Returns the text, or None. |
| `ask_number(title, initial=0, lowest=-1000000, highest=1000000, decimals=0)` | Opens the number pad. Returns the number, or None. |

## Image

A picture in memory, from display.load_image().

| Command | What it does |
|---|---|
| `.width()` | Width in pixels. |
| `.height()` | Height in pixels. |
| `.release()` | Frees its memory now instead of when it is no longer used. |

## Widget

Something made by ui: a label, button, toggle, slider, bar, row, item or joystick.

| Command | What it does |
|---|---|
| `.text(content)` | Changes its text. |
| `.value(new=None)` | Reads or sets the value of a slider, bar or toggle. |
| `.color(color)` | Changes the colour of its text. |
| `.background(color)` | Changes the colour behind it. |
| `.move(x, y)` | Moves it to a place of its own. |
| `.size(width, height)` | Changes its size. |
| `.visible(on=True)` | Shows or hides it. |
| `.enabled(on=True)` | Lets it be used, or greys it out. |
| `.remove()` | Takes it off the page. |
