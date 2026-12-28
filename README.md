# RemoteCompanion

Control a computer that runs the NVDA screen reader from another computer or from an Android phone. The keys you press
are sent to the remote computer, and you hear its speech and sounds here. This side does not need NVDA at all.

- The program for Windows has a window with your connections, and an icon in the system tray.
- The program for Linux is used in a console. The one for Windows can be too.
- The Android app sends the keys of a connected keyboard, or turns the touch screen into a keyboard.
- Several computers can be connected at the same time. One of them, the active one, gets the keys.

This is a modified copy of [NVDARemoteCompanion](https://github.com/gozaltech/NVDARemoteCompanion) by Beka
Gozalishvili (gozaltech).


## What you need

- On the remote computer: NVDA 2025.1 or later, which has Remote Access built in, or an older NVDA with the NVDA
  Remote add-on. Allow it to be controlled there, and note the server, the port and the key.
- For the Windows program: 64-bit Windows 10 or 11.
- For the Android app: Android 11 or later, on an ARM phone, 64-bit or 32-bit.
- For the Linux program: a 64-bit Intel or AMD computer with glibc 2.34 or later, such as Ubuntu 22.04.

When this project has a release, the built programs are on its [Releases](../../releases) page. Otherwise build them
yourself; the steps are further down.


## What is in this folder

- `README.md`: this file.
- `compiler.py`: builds the Windows program and the Android app.
- `VERSION`: the version number. See "The version".
- `CMakeLists.txt`: how the program for Windows and Linux is put together.
- `sample_config.json`: an example of the settings file.
- `src`: the source of the program. The Android app uses most of it too.
- `android`: the source of the Android app.
- `vendor`: other people's libraries that the build needs, each in a folder with its licence. The `README.txt` in it
  says which version it is, where it is from and how to replace it with a newer one.
- `build` and `Output`: made by building, and safe to delete. Nothing in them has to be downloaded again.


## The Windows program

### First steps

1. **Unpack** the zip into a folder of its own, for example `D:\RemoteCompanion`. Keep `prism.dll`,
   `nvdaControllerClient.dll` and `prism-licenses` beside the program.
2. **Start** `RemoteCompanion.exe`. Its window opens.
3. **Press** Control+N to add a connection.
4. **Fill in** the server, the port and the key. The port is 6837 unless you were given another. The name can be
   blank.
5. **Press** OK. The list says "Connected" as soon as the server has accepted the key.
6. **Press** Control+Alt+F12 to send your keys to the remote computer. The name of the connection is spoken.
7. **Press** Control+Alt+F12 again to get your keyboard back. It says "Local".

The program was called NVDARemoteCompanion before. The connections and settings you had in it are there at the first
start. They are copied: the old file stays as it is.

### The window

The list has your connections: the name, the status and the shortcut of each. The status is "Connected",
"Connecting", "Trying again" or "Not connected", with the reason when something went wrong.

- Enter, on a connection in the list, connects or disconnects it.
- Control+E, on a connection in the list, changes it.
- Control+Up and Control+Down, on a connection in the list, move it up and down.
- Control+Home and Control+End, on a connection in the list, move it to the top and to the bottom.
- Delete, on a connection in the list, deletes it. The program asks first.
- The Applications key, Shift+F10 or a right click, on a connection, opens a menu with all of these.

A new connection goes to the bottom. The order of the list is kept. It is also the order in which Control+Alt+F11 goes
from one computer to the next, and the order in the icon's menu.

Everything that is not for one connection alone is in the menu bar. Press Alt to go to it.

The File menu, or Alt+F:

- Add a connection, Control+N
- Connect all, F5: connects every connection that is not connected
- Disconnect all, F6: disconnects them all
- Reconnect all, F7: ends the connections there are, and makes them again. A computer that is not connected stays as
  it is
- Reinstall the keyboard hook: see "The keyboard" below
- Minimize to the system tray, Escape: leaves only the icon. The program goes on working
- Exit, Alt+F4: ends the program

The Options menu, or Alt+O. What is on is ticked, and every change is saved at once:

- Speak through, Use direct speech for NVDA, and Voice settings: see "Speech" and "The voice" below
- Play sounds: also the tones and sounds of the remote computers
- Start minimized to the system tray
- Shortcuts: a button for each shortcut of the program, with the keys it has now

The Help menu, or Alt+H, has About, with the version.

After Connect all and Disconnect all, the program says how many are connected, for example "All connected" or "2 of 3
connected". F5, F6 and F7 also say it when there is nothing to do. When a connection fails, a message says which one,
and why.

A connection has these settings:

- Name: what it is called; the server's name when it is blank
- Server, Port and Key
- Shortcut to this computer: makes it the active one
- Connect automatically: connect when the program starts, and right after you add it
- Speak what the other computer says
- Mute it while your keys are not sent to it
- Play its NVDA sounds

### Setting a shortcut

You press the keys, and do not have to write their names.

1. **Choose** the button of the shortcut: in Shortcuts, in the Options menu, or in Add or Edit for the shortcut to one
   computer. A small window opens.
2. **Press** the keys together, for example Control+Alt+F5. The small window closes, and the button has the new keys.
3. **Press** OK.

- Press Delete in the small window for no shortcut, or Escape to leave it as it is.
- A shortcut has Control, Alt or the Windows key in it, or is one of the keys from F1 on.
- Keys that are a shortcut already are refused, and the program says what they are for.

### The system tray

Press Escape in the window, or minimize it, and only the icon next to the clock is left: there is no window, and
nothing in the taskbar. The program goes on working. Alt+F4 is different: it ends the program.

To see the window again:

1. **Press** Windows+B to go to the system tray.
2. **Go** to the RemoteCompanion icon with the arrow keys. If it is not there, press Enter on "Show hidden icons"
   first.
3. **Press** Enter on it.

Starting the program once more shows the window too.

To start that way, turn on "Start minimized to the system tray" in the Options menu, or start the program with
`--background`.

The Applications key, Shift+F10 or a right click, on the icon, opens its menu:

- Show main window
- Connections: connect or disconnect each one
- Connect all, Disconnect all and Reconnect all
- Speak through
- Use direct speech for NVDA
- Voice settings
- Reinstall keyboard hook
- Exit

When Windows Explorer is started again, the icon comes back by itself.

### The keyboard

Press these on the computer you are sitting at. With one connection, Control+Alt+F12 is the only one you need.

- Control+Alt+F12 starts the sending of your keys to the remote computer. Pressed again, it gives you your keyboard
  back. While your keys are being sent, this is the only shortcut that works here: every other key goes to the remote
  computer.
- Control+Alt+F11 goes to the next connected computer, and makes it the active one. After the last comes the first.
- Control+Alt+Shift+F11 goes back to the previous one.
- A connection can have a shortcut of its own, which goes straight to it. For example, when Office has Control+Alt+F5,
  these keys make Office the active one whenever it is connected. Then press Control+Alt+F12 to send your keys to it.
- On Linux the first two are Control+Shift+F12 and Control+Shift+F11.
- More can be set in Shortcuts, in the Options menu: send the clipboard, reconnect everything, reinstall the keyboard
  hook, and exit. They have no key until you give them one.

Holding a shortcut down does no more than pressing it once, and its key never reaches the remote computer. You can
keep Control and Alt down and press F11 several times to go through the computers, and add Shift to go back.

When the connection is lost while your keys are being sent, the program says so and gives you your keyboard back.

The clipboard is sent as text. The program says "Clipboard sent", or why it was not: the clipboard is empty, another
program is using it, or the active computer is not connected.

If the NVDA key stops reaching the remote computer after NVDA was restarted on this one, reinstall the keyboard hook,
from the File menu, from the icon's menu, with the `reinstall-hook` command, or with a shortcut.

### Speech

The program speaks through your screen reader. It does so with [Prism](https://github.com/ethindp/prism), a library
that knows many of them. Without a screen reader it speaks with a voice of this computer.

- **Speak through**, in the Options menu and in the icon's menu, chooses what speaks. Automatic takes the screen
  reader that is running, and a voice when none is.
- The screen readers are NVDA, JAWS, ZoomText, ZDSR, PC-Talker, Boy PC Reader, Sense Reader, System Access and
  Window-Eyes. On Linux it is Orca.
- The voices are SAPI 5 and Windows OneCore. On Linux they are Speech Dispatcher and Spiel. Choose one of these to
  hear the remote computer in a voice of its own while your screen reader is running.
- When you choose a screen reader yourself, only that one speaks. While it is not running, the program is silent. It
  speaks as soon as the screen reader is started, and does not have to be restarted itself.
- Narrator cannot be chosen. With Automatic, a Narrator user hears a SAPI 5 voice.
- **Use direct speech for NVDA**, also in both places, leaves Prism out and speaks to NVDA on this computer directly.
  It is off at first. While it is on, the program is silent when NVDA is not running.

**Punctuation read twice?** The remote NVDA already puts the punctuation into words before it sends its speech.
Through Prism, the NVDA on this computer then adds its own. Do one of these:

- turn the punctuation level down in NVDA on this computer, with NVDA+P; or
- turn on "Use direct speech for NVDA". Your NVDA then adds no punctuation to the remote speech, whatever its level
  is. This needs NVDA 2024.1 or later.

### The voice

You can choose the voice, its speed, its pitch and its volume. They are used when a voice speaks, not when a screen
reader does.

In the window:

1. **Open** the Options menu.
2. **Choose** "Voice settings". It is in the icon's menu too.
3. **Set** the voice and the numbers.
4. **Press** Listen to hear them.
5. **Press** OK to keep them.

In a console, and on Linux:

1. **Type** `voices` for a numbered list of the voices.
2. **Type** `voice` and a number from the list, or a part of the name, for example `voice zira`.
3. **Type** `speed`, `pitch` or `volume` and a number, for example `speed 3`.

- Speed and pitch go from -10 to 10. 0 is the voice's own.
- Volume goes from 0 to 100.
- The default voice is the one your system uses. On Windows, SAPI 5's is chosen in Control Panel. The default voice
  also speaks when the voice you chose is no longer installed.
- SAPI 5 and OneCore have different voices. After you change from one to the other, choose the voice again.

### Only one at a time

Only one copy of the program runs at a time, because two would speak everything twice. Starting it again shows the
window of the one that is running. A copy in a console has no window to show, so a second one says "RemoteCompanion is
already running." and ends.

Close the program before you use `add-profile` from the command line: a running copy does not know of the new profile,
and leaves it out when it saves its settings.

### When a connection is lost

The program tries again every 5 seconds until it succeeds, and leaves the other connections alone. It does not try
again when you disconnected yourself, or when the server refused the key.

### In a console

Whoever prefers to type can use the program for Windows in a console, as it is on Linux:

```
RemoteCompanion.exe --console
```

It has no window and no icon then. The settings are the same ones.

Type a command at the `>` prompt. A connection is called a profile here, and is given by its whole name or its number.
Names can have spaces, and letters of any language.

- `status`: every profile, and whether it is connected
- `list` or `ls`: every profile with all its settings
- `connect` or `c`, with a profile: connect it; without one: connect all that are not connected
- `disconnect` or `dc`, with a profile: disconnect it
- `add`: a new profile; it asks for everything
- `add <name> <host> <key> [port] [shortcut] [auto_connect]`: the same in one line (no shortcut on Linux)
- `edit <profile> <field> <value>`: change a field, with the names from the settings file below. For example,
  `edit Office name My office PC` gives a new name, and `edit Office shortcut none` takes the shortcut away
- `move` or `mv`, with a profile and `up`, `down`, `top` or `bottom`: change its place in the list. For example,
  `move Office up` moves it up by one, and `move Office top` moves it to the top
- `delete` or `rm`, with a profile: delete it
- `save`: keep the connection given on the command line as a profile
- `clip`: send the text on the clipboard to the active computer
- `speak-through`: what can speak; with a name from that list: speak through it
- `voices`: the voices to choose from
- `voice`, with a number, a name or a part of a name: use this voice; with `default`: use the system's
- `speed`, `pitch` or `volume`, with a number: set it; without one: say what it is
- `reinstall-hook` or `hook`: reinstall the keyboard hook (Windows)
- `help` or `?`: this list
- `quit` or `exit`: exit

### The command line

```
RemoteCompanion.exe [connect] [options]
RemoteCompanion.exe add-profile [options]
RemoteCompanion.exe create-config [-c PATH]
RemoteCompanion.exe help [command]
```

- `-c`, `--config PATH`: the settings file to use
- `-h`, `--host HOST`, `-p`, `--port PORT` and `-k`, `--key KEY`: connect to this computer, and to no other. It is not
  saved until you choose Edit and then OK in the window, or type `save` in the console
- `-s`, `--shortcut KEY`: the shortcut of that connection
- `--cycle-shortcut KEY`: the shortcut for the next computer
- `--cycle-previous-shortcut KEY`: the shortcut for the previous computer
- `--console`: use the program in a console, without its window and icon (Windows)
- `-b`, `--background`: start minimized to the system tray (Windows)
- `--no-background`: start with the window, whatever the settings say (Windows)
- `--no-speech` and `--no-audio`: no speech, or no tones and sounds
- `-d`, `-v` or `-t`: write what happens to the console, in growing detail; on Windows together with `--console`

`help add-profile` lists the options of `add-profile`. On versions of Windows before Windows 11 24H2, a console window
can be there for a moment when the program starts.

### The settings file

The window, the icon's menu and the commands save what they change in a file, `remotecompanion.json`. You do not need
to open it. The program looks for it in the folder it is started in, and then in `%APPDATA%\RemoteCompanion` (on
Linux, `~/.config/RemoteCompanion`). `create-config` makes one with every setting in it, in the folder you are in, and
never replaces one that is there. `sample_config.json` is a filled-in example.

When there is none, the program copies the one of NVDARemoteCompanion, `nvdaremote.json`, from the same folder or from
`%APPDATA%\NVDARemoteCompanion` (on Linux, `~/.config/NVDARemoteCompanion`).

If you change the file yourself and there is a mistake in it, such as a missing comma, the program does not start. It
says in which line the mistake is, and changes nothing in the file. Correct it, then start the program again.

- `debug_level`: `warning`, `info`, `verbose` or `trace`
- `background`: `true` to start minimized to the system tray (Windows)
- `audio`: `false` for no tones and sounds
- `speak_through`: `automatic`, `nvda`, `jaws`, `zoomtext`, `zdsr`, `pc_talker`, `boy_pc_reader`, `sense_reader`,
  `system_access`, `window_eyes`, `sapi5` or `one_core`; on Linux `automatic`, `orca`, `speech_dispatcher` or `spiel`
- `direct_nvda_speech`: `true` to speak to NVDA directly (Windows)
- `voice`: used when a voice speaks
  - `name`: the whole name, as the `voices` command shows it; the system's voice when it is blank
  - `speed` and `pitch`: from -10 to 10
  - `volume`: from 0 to 100
- `shortcuts`: a shortcut that is blank, `""`, is off
  - `cycle`: choose the next connected computer
  - `cycle_previous`: choose the previous connected computer
  - `forward_keys`: turn the sending of keys on or off
  - `clipboard`: send the text on the clipboard
  - `reconnect`: connect everything again
  - `reinstall_hook`: reinstall the keyboard hook (Windows)
  - `exit`: exit
- `profiles`: one for each remote computer
  - `name`: what it is called; the server's name when it is blank
  - `host`, `port` and `key`: the server, its port and the key
  - `shortcut`: makes this computer the active one
  - `auto_connect`: `true` to connect when the program starts
  - `speech`: `false` to never hear its speech
  - `mute_on_local_control`: `true` to hear it only while your keys are sent to it
  - `forward_nvda_sounds`: `false` to not hear NVDA's sounds and tones from it

A shortcut is written like `ctrl+alt+f11`. It can have `ctrl`, `alt`, `shift` and `win`, and one key: a letter, a
digit, `f1` to `f24`, `space`, `enter`, `escape`, `tab`, `backspace`, `insert`, `delete`, `home`, `end`, `pageup`,
`pagedown`, `up`, `down`, `left`, `right`, `pause`, `printscreen`, `capslock` or `numlock`.


## The Android app

### First steps

1. **Install** the app. Android asks to allow the installation, because the app does not come from Google Play.
2. **Create** a connection: Add Profile, in the Profiles tab.
3. **Enable** Keyboard Capture, in the Settings tab. It opens Android's accessibility settings: turn on
   RemoteCompanion there. Without it, a keyboard only works while the app is open, and touch control does not work
   together with a screen reader. On Android 13 and later, Android may first refuse this for an app that did not come
   from a store. Open the app's page in Android's settings, choose More options, then "Allow restricted settings", and
   try again.
4. **Connect**: double tap the profile.
5. **Turn on** Send Keys to Remote. Everything you type on a connected keyboard now goes to the remote computer.
   Control+Alt+F12 on the keyboard does the same, and turns it off again. Control+Alt+F11 and Control+Alt+Shift+F11
   go to the next and the previous connected computer.

### The menu of a profile

A double tap on a profile connects it, and disconnects it again. Everything else is in its menu:

1. **Double tap and hold** the profile. A screen reader has the same choices in its own menu of actions.
2. **Choose** what to do.

- Set as active profile chooses this computer for your keys, the clipboard and touch control. It is there while
  another connected one is active. If your keys were being sent, turn on Send Keys to Remote again.
- Send Clipboard to Remote is there while the profile is connected.
- Edit opens its settings.
- Move up, Move down, Move to the top and Move to the bottom change its place in the list. The app then says the new
  place, for example "Office: 1 of 3".
- Delete Profile asks first.

A new profile goes to the bottom. The order of the list is kept. It is also the order in which Control+Alt+F11 goes
from one computer to the next.

### If you have the old app

For Android, RemoteCompanion is another app than the old NVDA Remote Companion, so both can be on the phone. Take your
connections over like this:

1. **Export** them in the old app: Export Configuration, in the Settings tab.
2. **Import** the file in RemoteCompanion: Import Configuration, in the Settings tab.
3. **Uninstall** the old app. With Keyboard Capture on in both, both would take the keys.

### Touch control

Touch Control, in the Profiles tab, turns the whole screen into a touch pad for the active computer. TalkBack leaves
the touches there to the app, so its own gestures do not get in the way.

- Swipe with one finger: the arrow keys
- Double tap with one finger: Enter
- Swipe right or left with two fingers: Tab or Shift+Tab
- Double tap with two fingers: Escape
- Tap once with three fingers: switch between text mode and object mode
- Double tap with four fingers: leave touch control

In object mode, one finger uses NVDA's object navigation: left and right for the previous and next object, up for the
object that contains this one, down for the first object inside it, and a double tap to activate it.

The bottom fifth of the screen has the modifier keys, from left to right: Control, Shift, Alt, Windows and NVDA. Slide
a finger over them to hear their names; this presses nothing. Double tap one to hold it down, and double tap it again
to let go. For Control+Right arrow, double tap Control, then swipe right. Leaving touch control lets go of all of
them.

Touch control sends keys by itself. It ends when the connection is lost.

### When the app loses a connection

The app tries again every 5 seconds until it succeeds. The profile shows "Trying to connect" in the meantime.

- It does this for a connection that is lost, also when the phone changes from Wi-Fi to mobile data.
- It does this for a profile that connects automatically and cannot be reached when the app starts.
- Disconnect stops it.
- It does not try again when the server refused the key.

### Speech in the app

The app speaks with a text-to-speech voice of its own, or through the screen reader on the phone: Speech output, in
the Settings tab. Prism and direct speech for NVDA are for computers only.

For its own voice, the same tab has the text-to-speech engine, the voice, the pitch, the rate and the volume. The list
has the voices of that engine that are on the phone and work without the internet.

### Exit

Exit, at the top of the app and in its notification, ends the connections and closes the app. Removing the app from
the recent apps does the same. Keyboard Capture stays on in Android's settings, but does nothing until you open the
app again.

### Updates

Check for Updates, in the About tab, looks at the [releases](../../releases) of this project. It can only install a
release that was signed with the same key as the app on the phone, so not over an app you signed with a key of your
own.


## Building with compiler.py

`compiler.py` builds the Windows program and the Android app. Double-click it, and choose from its menu:

1. Build the Windows program and the Android app
2. Build the Windows program alone
3. Build the Android app alone
4. Build the Android app and put it on a phone
5. Put the newest built app on a phone, without building
6. Make a test build of the Android app, signed with this computer's own key
7. Show what a build would do and what is missing for it, without building anything

Choice 7 tells you which of the tools below you still need. Every choice can be typed too; `py compiler.py --help`
lists them.

What it makes:

- `build\RemoteCompanion`: the Windows program, ready to run
- `Output\RemoteCompanion-windows-x64-<version>.zip`: the same, packed
- `Output\RemoteCompanion-<version>.apk`: the Android app

### The version

The version is the number in the file `VERSION`: the year, the month, the day, and the build of that day. `26.12.28-1`
is the first build of 28 December 2026, and `26.12.28-2` is the second. To make a new version:

1. **Open** `VERSION` in Notepad.
2. **Write** the date of today and the build, in place of the number that is there.
3. **Save** the file.
4. **Build**. The zip, the APK and the Android app now have the new number.

- The year, the month and the day have two digits each. The build starts at 1 again every day.
- When there is no file `VERSION`, a build makes it, with the date of today and build 1.
- Android does not put a lower version over a higher one.
- For a release on GitHub, the tag is the same number, for example `26.12.28-1`. Check for Updates in the Android app
  compares that tag with its own version.

### What both need

Download and install these two. Both installers can be left at their defaults, except where it says otherwise.

- Python 3.14.7, which runs `compiler.py`. File
  [python-3.14.7-amd64.exe](https://www.python.org/ftp/python/3.14.7/python-3.14.7-amd64.exe), 33 MB. [All
  versions](https://www.python.org/downloads/windows/). It is right when `py --version` answers with the version.
- Git 2.54.0, which gets this project. The build itself does not use it. File
  [Git-2.54.0-64-bit.exe](https://github.com/git-for-windows/git/releases/download/v2.54.0.windows.1/Git-2.54.0-64-bit.exe),
  65 MB. [All versions](https://github.com/git-for-windows/git/releases). It is right when `git --version` answers
  with the version.

Then get the project, in a folder of your choice. The path of the folder must not have a square bracket or an `&` in
it, and for the Android app it can have 78 characters at most.

```
git clone https://github.com/lbk2907/RemoteCompanion
```

### Building the Windows program

You need about 7 GB of free space.

1. **Download** Visual Studio Build Tools 2026, the C++ compiler. File
   [vs_BuildTools.exe](https://aka.ms/vs/stable/vs_buildtools.exe), 6 MB; it downloads about 2 GB more. This project
   was built with compiler version 14.51. [All
   versions](https://learn.microsoft.com/visualstudio/releases/2026/release-history).
2. **Install** it with "Desktop development with C++" selected. Keep "C++ CMake tools for Windows" selected in the
   list of what it includes: that is CMake 4.3.1 and Ninja 1.13.2, which need not be downloaded on their own. Any
   CMake from 3.25 will do.
3. **Build** with choice 2 of `compiler.py`. It downloads nothing.
4. **Start** `build\RemoteCompanion\RemoteCompanion.exe`.

These libraries need not be downloaded: the files that the build uses are in the project's `vendor` folder. The
Android app is built with Mbed TLS and JSON for Modern C++ too.

- [Prism 0.18.4](https://github.com/ethindp/prism/releases/tag/v0.18.4): speech through the screen readers.
  [All versions](https://github.com/ethindp/prism/releases)
- [Mbed TLS 3.6.4](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.4): the encrypted connection.
  [All versions](https://github.com/Mbed-TLS/mbedtls/releases)
- [JSON for Modern C++ 3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0): the settings and
  messages. [All versions](https://github.com/nlohmann/json/releases)
- [NVDA 2025.2 controller client](https://download.nvaccess.org/releases/2025.2/): direct speech for NVDA. [All
  versions](https://download.nvaccess.org/releases/)

### Building the Android app

You need about 6 GB of free space. Android Studio is not needed. Python, Git and the project, under "What both need"
above, come first.

Everything for Android goes into one folder, `C:\Android`. You download each thing yourself, and `compiler.py` finds
it there. When you are done, the folder looks like this:

- `C:\Android\cmdline-tools\latest`: Google's command-line tools
- `C:\Android\platforms`, `build-tools`, `cmake`, `ndk` and `platform-tools`: the other parts from Google
- `C:\Android\Gradle\gradle-9.7.1`: Gradle, which builds the app
- `C:\Android\Keys`: your signing key

When you unpack a zip with "Extract All", Windows adds the name of the zip to the end of the folder it offers. Replace
the whole path with the folder that the step names.

#### Java

1. **Download** a Java development kit, Temurin 21.0.12.1. File
   [OpenJDK21U-jdk_x64_windows_hotspot_21.0.12.1_1.msi](https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.12.1%2B1/OpenJDK21U-jdk_x64_windows_hotspot_21.0.12.1_1.msi),
   179 MB. [All versions](https://adoptium.net/temurin/releases/). Java 17 or later will do.
2. **Install** it, with everything left as it is. `compiler.py` finds it in its usual folder; for another folder, set
   `JAVA_HOME` to it.
3. **Check** it: open a new command prompt and type `java -version`. It answers with the version.

#### The Android tools

1. **Download** the Android command-line tools 22.0. File
   [commandlinetools-win-15859902_latest.zip](https://dl.google.com/android/repository/commandlinetools-win-15859902_latest.zip),
   156 MB. The newest version is under "Command line tools only" on [this page](https://developer.android.com/studio).
2. **Make** the folder `C:\Android`, and in it the folder `cmdline-tools`.
3. **Unpack** the zip into `C:\Android\cmdline-tools`. The zip holds one folder, which is also called `cmdline-tools`.
4. **Rename** that inner folder, `C:\Android\cmdline-tools\cmdline-tools`, to `latest`.
5. **Check** it: in a command prompt, type `C:\Android\cmdline-tools\latest\bin\sdkmanager.bat --version`. It answers
   with the version.
6. **Get** the other parts, 900 MB to download. In the command prompt, type:

   ```
   C:\Android\cmdline-tools\latest\bin\sdkmanager.bat --sdk_root=C:\Android "platforms;android-37.0" "build-tools;36.0.0" "cmake;3.22.1" "ndk;28.2.13676358" "platform-tools"
   ```

7. **Accept** Google's licences, which it shows before it downloads: type `y` and press Enter each time it asks.

#### Gradle

1. **Download** Gradle 9.7.1. File
   [gradle-9.7.1-bin.zip](https://services.gradle.org/distributions/gradle-9.7.1-bin.zip), 151 MB. [All
   versions](https://gradle.org/releases/). It has to be this version: `compiler.py` uses no other.
2. **Make** the folder `C:\Android\Gradle`.
3. **Unpack** the zip into `C:\Android\Gradle`. The zip holds one folder, `gradle-9.7.1`, which keeps its name. Other
   versions of Gradle can be beside it.
4. **Check** it: in a command prompt, type `C:\Android\Gradle\gradle-9.7.1\bin\gradle.bat --version`. It answers with
   the version.

#### The signing key

You make it once. Android only updates an app with one that has the same key, so keep the file and its password safe,
and never put them in this project. A key you already have can be used too: put it in `C:\Android\Keys`.

1. **Make** the folder `C:\Android\Keys`.
2. **Make** the key. In a command prompt, type:

   ```
   "C:\Program Files\Eclipse Adoptium\jdk-21.0.12.101-hotspot\bin\keytool.exe" -genkeypair -keystore C:\Android\Keys\mykey.p12 -storetype PKCS12 -alias mykey -keyalg RSA -keysize 4096 -validity 10000
   ```

   It asks for a password and your name.
3. **Set** the password in `ANDROID_KEYS_PASSWORD`, so that `compiler.py` can open the key. Open the Start menu,
   search for "Edit environment variables for your account", choose New, and give it that name and the password.

#### The app

1. **Check** that nothing is missing, with choice 7 of `compiler.py`.
2. **Build** with choice 3. It asks where your key is, and offers the one in `C:\Android\Keys`. With several keys
   there, set `ANDROID_KEYSTORE` to the path of the one to offer. The first build downloads the app's Java and
   Kotlin libraries into Gradle's own folder, outside the project, and takes several minutes.
3. **Find** the app in the project's `Output` folder: `RemoteCompanion-<version>.apk`.

#### Another folder or another Gradle

To have the tools in another folder than `C:\Android`, use that folder in every step above, then tell `compiler.py`
where it is:

```
setx ANDROID_HOME "D:\My Android folder"
```

The key alone is still looked for in `C:\Android\Keys`, unless `ANDROID_KEYSTORE` names it.

To try another version of Gradle, unpack it beside the first one, and change `GRADLE = '9.7.1'` near the top of
`compiler.py`.

#### On a phone

1. **Turn on** USB debugging on the phone. It is in Developer options, which appear in Android's settings after
   tapping Build number seven times.
2. **Connect** the phone with a USB cable, and allow debugging when the phone asks.
3. **Install** with choice 5 of `compiler.py`. Or copy the `.apk` to the phone and open it there.

If the phone already has this app from someone else, Android does not put yours over it, because the keys differ.
`compiler.py` says so, and asks before it uninstalls the old one. Its profiles are lost with it: export them first, in
the app's Settings tab, and import them afterwards.

### Errors that are known to happen

- "cannot be replaced: close the program that has it open": the Windows program is still running, maybe
  only as an icon in the system tray. Exit it, then build again.
- "the password in ANDROID_KEYS_PASSWORD does not open ...": the password belongs to another key.
- "none is connected with USB debugging on", with the phone plugged in: check that the phone is unlocked, and that it
  asked to allow debugging.


## Building on Linux

For Ubuntu 22.04 or later, on a 64-bit Intel or AMD computer. The build downloads Prism for Linux, 108 MB; the other
libraries are in the project. These steps have not been tried on a computer with Linux since Prism was added.

1. **Install** the tools. CMake has to be 3.25 or later; on Ubuntu 22.04, get a newer one from
   [cmake.org](https://cmake.org/download/).

   ```
   sudo apt install build-essential cmake git ninja-build libdbus-1-dev libglib2.0-dev
   ```

2. **Get** the project:

   ```
   git clone https://github.com/lbk2907/RemoteCompanion
   cd RemoteCompanion
   ```

3. **Prepare** the build:

   ```
   cmake -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
   ```

4. **Build** it:

   ```
   cmake --build build-linux
   ```

5. **Start** it. Keep `libprism.so` and `prism-licenses` beside it:

   ```
   ./build-linux/bin/remotecompanion
   ```

The window, the icon and `--background` are for Windows only.


## Credits

- The original program and app: Beka Gozalishvili, [gozaltech](https://github.com/gozaltech/NVDARemoteCompanion). You
  can support that work through [PayPal](https://paypal.me/gozaltech), and reach the author on
  [Telegram](https://t.me/gozaltech).
- Speech: [Prism](https://github.com/ethindp/prism), under the Mozilla Public License 2.0. Its licences, and those of
  the libraries in it, are in the `prism-licenses` folder beside the program.
