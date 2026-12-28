# NVDA Remote Companion

Control a computer that runs the NVDA screen reader from another computer or from an Android phone. The keys you press
are sent to the remote computer, and you hear its speech and sounds here. This side does not need NVDA at all.

- The program for Windows and Linux runs in a console window or, on Windows, as an icon in the notification area.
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
- `CMakeLists.txt`: how the program for Windows and Linux is put together. The build downloads the libraries it names.
- `sample_config.json`: an example of the settings file.
- `src`: the source of the program. The Android app uses most of it too.
- `android`: the source of the Android app.
- `build` and `Output`: made by building, and safe to delete.


## The Windows program

### First steps

1. **Unpack** the zip into a folder of its own, for example `D:\NVDARemoteCompanion`. Keep `prism.dll`,
   `nvdaControllerClient.dll` and `prism-licenses` beside the program.
2. **Create** a connection. Open a command prompt in that folder and type:

   ```
   nvda_remote_companion.exe add-profile
   ```

   It asks for a name, the server, the port (6837 unless you were given another) and the key.
3. **Start** `nvda_remote_companion.exe`. It says "Connected" once the remote computer can be reached.
4. **Press** Control+Alt+F12 to send your keys to the remote computer. The name of the connection is spoken.
5. **Press** Control+Alt+F12 again to get your keyboard back. It says "Local".

### The keyboard

- Control+Alt+F12 turns the sending of keys on and off. While it is on, this is the only shortcut that works here:
  every other key goes to the remote computer.
- Control+Alt+F11 chooses the next connected computer as the active one.
- A connection can have a shortcut of its own, which makes it the active one at once.
- On Linux these two are Control+Shift+F12 and Control+Shift+F11.
- More shortcuts can be set in the settings file: send the clipboard, reconnect everything, reinstall the keyboard
  hook, and exit. They have no key until you give them one.

When the connection is lost while your keys are being sent, the program says so and gives you your keyboard back.

If the NVDA key stops reaching the remote computer after NVDA was restarted on this one, reinstall the keyboard hook,
from the icon's menu, with the `reinstall-hook` command, or with a shortcut.

### Speech

The program speaks through [Prism](https://github.com/ethindp/prism), a library that knows many screen readers.

- **Speak through**, in the icon's menu, chooses the screen reader. Automatic takes the one that is running, and a
  Windows voice when none is. The others are NVDA, JAWS, ZoomText, ZDSR, PC-Talker, Boy PC Reader, Sense Reader,
  System Access and Window-Eyes. On Linux it is Orca.
- When you choose a screen reader yourself, only that one speaks. While it is not running, the program is silent. It
  speaks as soon as the screen reader is started, and does not have to be restarted itself.
- Narrator cannot be chosen: it only speaks for a program that has a window. With Automatic, a Narrator user hears a
  Windows voice.
- **Use direct speech for NVDA**, in the icon's menu, leaves Prism out and speaks to NVDA on this computer directly.
  It is off at first. While it is on, the program is silent when NVDA is not running.

**Punctuation read twice?** The remote NVDA already puts the punctuation into words before it sends its speech.
Through Prism, the NVDA on this computer then adds its own. Do one of these:

- turn the punctuation level down in NVDA on this computer, with NVDA+P; or
- turn on "Use direct speech for NVDA". Your NVDA then adds no punctuation to the remote speech, whatever its level
  is. This needs NVDA 2024.1 or later.

### The icon in the notification area

Start the program without a console window to get the icon, with `--background` or with `"background": true` in the
settings file. Its menu has:

- Reconnect all
- Profiles: connect or disconnect each one
- Speak through
- Use direct speech for NVDA
- Reinstall keyboard hook
- Exit

### When a connection is lost

The program tries again every 5 seconds until it succeeds, and leaves the other connections alone. It does not try
again when you disconnected yourself, or when the server refused the key.

### Commands

In the console window, type a command at the `>` prompt. A profile is given by its name or its number.

- `status`: every profile, and whether it is connected
- `list` or `ls`: every profile with all its settings
- `connect` or `c`, with a profile: connect it; without one: connect all that are not connected
- `disconnect` or `dc`, with a profile: disconnect it
- `add`: a new profile; it asks for everything
- `add <name> <host> <key> [port] [shortcut] [auto_connect]`: the same in one line (no shortcut on Linux)
- `edit <profile> <field> <value>`: change a field, with the names from the settings file below
- `delete` or `rm`, with a profile: delete it
- `save`: keep the connection given on the command line as a profile
- `clip`: send the text on the clipboard to the active computer
- `reinstall-hook` or `hook`: reinstall the keyboard hook (Windows)
- `help` or `?`: this list
- `quit` or `exit`: exit

### The command line

```
nvda_remote_companion.exe [connect] [options]
nvda_remote_companion.exe add-profile [options]
nvda_remote_companion.exe create-config [-c PATH]
nvda_remote_companion.exe help [command]
```

- `-c`, `--config PATH`: the settings file to use
- `-h`, `--host HOST`, `-p`, `--port PORT` and `-k`, `--key KEY`: connect to this computer, and leave out the profiles
  in the settings file
- `-s`, `--shortcut KEY`: the shortcut of that connection
- `--cycle-shortcut KEY`: the shortcut for the next computer
- `-b`, `--background`: no console window, only the icon (Windows)
- `--no-background`: with a console window, whatever the settings file says
- `--no-speech` and `--no-audio`: no speech, or no tones and sounds
- `-d`, `-v` or `-t`: write what happens to the console, in growing detail

`help add-profile` lists the options of `add-profile`.

### The settings file

The file is `nvdaremote.json`. The program looks for it in the folder it is started in, and then in
`%APPDATA%\NVDARemoteCompanion` (on Linux, `~/.config/NVDARemoteCompanion`). `create-config` makes one with every
setting in it, in the folder you are in. Commands and the icon's menu save what they change. `sample_config.json` is a
filled-in example.

- `debug_level`: `warning`, `info`, `verbose` or `trace`
- `background`: `true` to start without a console window (Windows)
- `audio`: `false` for no tones and sounds
- `speak_through`: `automatic`, `nvda`, `jaws`, `zoomtext`, `zdsr`, `pc_talker`, `boy_pc_reader`, `sense_reader`,
  `system_access` or `window_eyes`; on Linux `automatic` or `orca`
- `direct_nvda_speech`: `true` to speak to NVDA directly (Windows)
- `shortcuts`: a shortcut that is blank, `""`, is off
  - `cycle`: choose the next connected computer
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
3. **Enable** Keyboard Capture, in the Settings tab. It opens Android's accessibility settings: turn on NVDA Remote
   Companion there. Without it, a keyboard only works while the app is open, and touch control does not work together
   with a screen reader. On Android 13 and later, Android may first refuse this for an app that did not come from a
   store. Open the app's page in Android's settings, choose More options, then "Allow restricted settings", and try
   again.
4. **Connect**: double tap the profile.
5. **Turn on** Send Keys to Remote. Everything you type on a connected keyboard now goes to the remote computer.
   Control+Alt+F12 on the keyboard does the same, and turns it off again.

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

### Speech in the app

The app speaks with a text-to-speech voice of its own, or through the screen reader on the phone: Speech output, in
the Settings tab. Prism and direct speech for NVDA are for computers only.

### Exit

Exit, at the top of the app and in its notification, ends the connections and closes the app. Removing the app from
the recent apps does the same. Keyboard Capture stays on in Android's settings, but does nothing until you open the
app again.

### Updates

Check for Updates, in the About tab, looks at the releases of the original project. Those are signed by its author, so
the app refuses to install them over one that was signed by someone else.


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

- `build\NVDARemoteCompanion`: the Windows program, ready to run
- `Output\nvda_remote_companion-windows-x64-<version>.zip`: the same, packed
- `Output\NVDARemoteCompanion-v<version>.apk`: the Android app

The version is the newest version tag in Git, such as `v1.8.2`.

### What both need

Download and install these two. Both installers can be left at their defaults, except where it says otherwise.

- Python 3.14.7, which runs `compiler.py`. File
  [python-3.14.7-amd64.exe](https://www.python.org/ftp/python/3.14.7/python-3.14.7-amd64.exe), 33 MB. [All
  versions](https://www.python.org/downloads/windows/). It is right when `py --version` answers with the version.
- Git 2.54.0, which gets this project and the encryption library. File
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
3. **Build** with choice 2 of `compiler.py`. The first build downloads the libraries by itself.
4. **Start** `build\NVDARemoteCompanion\nvda_remote_companion.exe`.

These libraries need not be downloaded by you; the build gets them and checks which version it has:

- [Prism 0.18.4](https://github.com/ethindp/prism/releases/tag/v0.18.4), 84 MB: speech through the screen readers.
  [All versions](https://github.com/ethindp/prism/releases)
- [Mbed TLS 3.6.4](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.4), 5 MB: the encrypted connection.
  [All versions](https://github.com/Mbed-TLS/mbedtls/releases)
- [JSON for Modern C++ 3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0), 0.1 MB: the settings and
  messages. [All versions](https://github.com/nlohmann/json/releases)
- [NVDA 2025.2 controller client](https://download.nvaccess.org/releases/2025.2/), 3 MB: direct speech for NVDA. [All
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
   there, set `ANDROID_KEYSTORE` to the path of the one to offer. The first build downloads the app's libraries, and
   takes several minutes.
3. **Find** the app in the project's `Output` folder: `NVDARemoteCompanion-v<version>.apk`.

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

- "cannot be replaced: close the program that has it open": the Windows program is still running. Exit it, then build
  again.
- "the password in ANDROID_KEYS_PASSWORD does not open ...": the password belongs to another key.
- "none is connected with USB debugging on", with the phone plugged in: check that the phone is unlocked, and that it
  asked to allow debugging.
- The Windows build stops while it downloads: run it again; it goes on with what is missing.


## Building on Linux

For Ubuntu 22.04 or later, on a 64-bit Intel or AMD computer. The libraries are downloaded by the build. These steps
have not been tried on a computer with Linux since Prism was added.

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
   ./build-linux/bin/nvda_remote_companion
   ```

The icon and running without a console window are for Windows only.


## Credits

- The original program and app: Beka Gozalishvili, [gozaltech](https://github.com/gozaltech/NVDARemoteCompanion). You
  can support that work through [PayPal](https://paypal.me/gozaltech), and reach the author on
  [Telegram](https://t.me/gozaltech).
- Speech: [Prism](https://github.com/ethindp/prism), under the Mozilla Public License 2.0. Its licences, and those of
  the libraries in it, are in the `prism-licenses` folder beside the program.
