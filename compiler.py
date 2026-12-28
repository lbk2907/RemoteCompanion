"""Build RemoteCompanion: the Windows program with CMake, and the Android app with Gradle.

Double-click this file, or run py compiler.py with nothing after it, and it offers a numbered menu, then
waits for Enter at the end so you can hear how it went.  Every choice is also a flag:

    py compiler.py --all        the Windows program and the Android app
    py compiler.py --windows    the Windows program alone
    py compiler.py --android    the Android app alone, signed with your key
    py compiler.py --phone      the Android app, then put it on a phone
    py compiler.py --install    put the newest signed app in Output on a phone, without building
    py compiler.py --test       the Android app as a test build, signed with this computer's own key
    py compiler.py --dry-run    say what is here, what is missing and what a build would do; build nothing
    py compiler.py --key PATH   sign with the key at PATH (typed only: the menu asks)

What a build makes, <version> being the number in the file VERSION:

    build\\RemoteCompanion                               the Windows program, ready to run or to copy
    Output\\RemoteCompanion-windows-x64-<version>.zip  the same, packed
    Output\\RemoteCompanion-<version>.apk                the Android app
    Output\\RemoteCompanion-<version>-TEST.apk           a test build of it

build and Output are safe to delete.  The libraries the build needs are in vendor, not there; build\\windows is
kept between builds only because making those libraries again takes a while.

The app is signed with the key --key names, or else the one ANDROID_KEYSTORE names, or else the only .p12 or
.jks file in C:\\Android\\Keys.  ANDROID_KEYS_PASSWORD holds its password; neither is written in this project.
Without a key no app is made, except as a test build: Android refuses to put an app over one signed with
another key.  See "Building the Android app" in README.md.
"""
from __future__ import annotations

import argparse
import glob
import os
import re
import shutil
import stat
import subprocess
import sys
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == 'nt'
PROGRAM = 'RemoteCompanion'
EXE = 'RemoteCompanion.exe'

BUILD = os.path.join(HERE, 'build')
OUTPUT = os.path.join(HERE, 'Output')
VERSION = os.path.join(HERE, 'VERSION')
CMAKE_WORK = os.path.join(BUILD, 'windows')
PROGRAM_FOLDER = os.path.join(BUILD, PROGRAM)
#: what goes beside the program from the project's own folder
SIDE_FILES = ('README.md', 'sample_config.json')

ANDROID = os.path.join(HERE, 'android')
PACKAGE = 'com.remotecompanion.android'
#: where the README has the Android tools unpacked, used when ANDROID_HOME is not set
ANDROID_TOOLS = r'C:\Android' if WINDOWS else os.path.expanduser('~/Android')
KEYS = os.path.join(ANDROID_TOOLS, 'Keys')
KEYS_PASSWORD = 'ANDROID_KEYS_PASSWORD'
#: the parts of the Android SDK the app is built with, as sdkmanager names them.  The NDK and the build tools are
#: the ones the Android plugin in android\\gradle\\libs.versions.toml asks for by itself
SDK_PARTS = ('platforms;android-37.0', 'build-tools;36.0.0', 'cmake;3.22.1', 'ndk;28.2.13676358', 'platform-tools')
#: the one Gradle the app is built with: another version beside it, there for another project, is left alone
GRADLE = '9.7.1'
JAVA_OLDEST = 17
#: the longest path of the project that the app can be built in: Windows allows 259 characters, and the encryption
#: library's files need up to 180 below the project
LONGEST_PATH = 78


def say(text: str = '') -> None:
    print(text, flush=True)


def shown(path: str) -> str:
    """A path as it is said: from the project's folder when it is inside it."""
    inside = os.path.relpath(path, HERE) if os.path.splitdrive(path)[0] == os.path.splitdrive(HERE)[0] else path
    return path if inside.startswith('..') else inside


def output_of(cmd: list, env: dict | None = None) -> str:
    """What a short command says, or '' when it fails or is not there."""
    try:
        run = subprocess.run(cmd, capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL,
                             cwd=HERE, env=env, timeout=120)
    except (OSError, subprocess.SubprocessError):
        return ''
    return run.stdout + run.stderr if run.returncode == 0 else ''


def version() -> str:
    """The number in VERSION, which the app reads too (android/app/build.gradle.kts), or '' when it is not right.  It
    is a date and the build of that day: 26.12.28-1.  Without the file it is today's first build."""
    try:
        with open(VERSION, encoding='utf-8') as fh:
            said = fh.read().strip()
    except FileNotFoundError:
        return time.strftime('%y.%m.%d') + '-1'
    except (OSError, UnicodeDecodeError):
        return ''
    date_and_build = r'[0-9]{2}\.(0[1-9]|1[0-2])\.(0[1-9]|[12][0-9]|3[01])-[1-9][0-9]?'
    return said if re.fullmatch(date_and_build, said) else ''


def make_version() -> None:
    """Write VERSION when it is not there, for the app to read and for the next build to go on with."""
    if not os.path.exists(VERSION):
        started = version()
        with open(VERSION, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(started + '\n')
        say('There was no file VERSION, so it is made with %s.' % started)


def version_problem() -> list:
    return [] if version() else ['the file VERSION has no right version number: write one in it, such as 26.12.28-1']


def version_said() -> str:
    said = 'the version is %s' % version() if version() else version_problem()[0]
    return said[0].upper() + said[1:] + '.'


def user_setting(name: str) -> str:
    """A variable as it stands for this user now.  A window keeps the variables it was opened with, so on Windows
    the saved one is read when this window has none, or has one that names a file no longer there."""
    value = os.environ.get(name, '').strip()
    if not WINDOWS or (value and (name == KEYS_PASSWORD or os.path.exists(value))):
        return value
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, 'Environment') as key:
            return winreg.ExpandEnvironmentStrings(str(winreg.QueryValueEx(key, name)[0])).strip() or value
    except OSError:
        return value


# --- the Windows program -----------------------------------------------------------------------------

def find_vcvars() -> str:
    """The script of the newest Visual Studio, or its Build Tools, that sets up the 64-bit C++ compiler."""
    found = []
    for base in (os.environ.get('ProgramFiles', ''), os.environ.get('ProgramFiles(x86)', '')):
        if base:
            found += glob.glob(os.path.join(glob.escape(base), 'Microsoft Visual Studio', '*', '*', 'VC', 'Auxiliary',
                                            'Build', 'vcvars64.bat'))
    # "2022" is version 17, and the versions after it have their folder named by the number itself
    years = {'2017': 15, '2019': 16, '2022': 17}

    def newest(path: str) -> int:
        name = path.split(os.sep)[-6]
        return years.get(name, int(name) if name.isdigit() else 0)
    return max(found, key=newest, default='')


def compiler_env(vcvars: str) -> dict:
    """The environment vcvars64.bat sets up, for running CMake in."""
    run = subprocess.run('cmd /d /s /c ""%s" >nul 2>&1 && set"' % vcvars, capture_output=True, text=True,
                         errors='replace', stdin=subprocess.DEVNULL)
    return dict(line.split('=', 1) for line in run.stdout.splitlines() if '=' in line[1:])


def folder_problem() -> list:
    """What is wrong with the path of the project: CMake, which both builds use, breaks on these characters."""
    bad = [character for character in '[]&' if character in HERE]
    return ['the path of the project has %s in it: CMake cannot build in such a folder, so rename or move it'
            % ' and '.join(bad)] if bad else []


def windows_plan() -> tuple[list, dict]:
    """What would stop the build of the Windows program, in plain words, and the environment to build it in."""
    if not WINDOWS:
        return ['this builds the Windows program, so it has to run on Windows; README.md has the commands for Linux'], {}
    vcvars = find_vcvars()
    if not vcvars:
        return ['the C++ compiler is not there: install Visual Studio Build Tools with "Desktop development with C++"'], {}
    env = compiler_env(vcvars)
    path = next((value for name, value in env.items() if name.upper() == 'PATH'), '')
    found = folder_problem() + version_problem()
    for tool, remedy in (('cl', 'add "Desktop development with C++" in the Visual Studio Installer'),
                         ('cmake', 'add "C++ CMake tools for Windows" in the Visual Studio Installer'),
                         ('ninja', 'it comes with "C++ CMake tools for Windows" in the Visual Studio Installer')):
        if not shutil.which(tool, path=path):
            found.append('%s is not there: %s' % (tool, remedy))
    return found, env


def remove_folder(path: str) -> None:
    """Delete a folder a build made, the read-only files in it too, which Windows does not delete by itself."""
    def make_writable(function, name, _error):
        os.chmod(name, stat.S_IWRITE)
        function(name)
    shutil.rmtree(path, **{'onexc' if sys.version_info >= (3, 12) else 'onerror': make_writable})


def forget_moved_work() -> None:
    """CMake's work folder names the folder it was made in, and is of no use in another one."""
    try:
        with open(os.path.join(CMAKE_WORK, 'CMakeCache.txt'), encoding='utf-8', errors='replace') as fh:
            made_in = re.search(r'^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$', fh.read(), re.M)
    except OSError:
        return
    if made_in and os.path.normcase(os.path.normpath(made_in.group(1))) != os.path.normcase(HERE):
        say('  the project was moved since the last build, so %s is made again.' % shown(CMAKE_WORK))
        remove_folder(CMAKE_WORK)


def build_windows() -> tuple[int, str]:
    """Build the Windows program, put it together in its folder and pack it.  Returns the exit status and the line
    the summary gives it."""
    say('building the Windows program ...')
    found, env = windows_plan()
    if found:
        say('it cannot be built:')
        for problem in found:
            say('  ' + problem)
        return 2, 'the Windows program was not made: %s.' % '; '.join(p.split(': ')[0] for p in found)
    forget_moved_work()
    if not os.path.isfile(os.path.join(CMAKE_WORK, 'CMakeCache.txt')):
        say('  the first build makes the libraries too, and takes a few minutes.')
    started = time.perf_counter()
    path = next(value for name, value in env.items() if name.upper() == 'PATH')
    cmake = shutil.which('cmake', path=path)
    for step in ([cmake, '-S', HERE, '-B', CMAKE_WORK, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release'],
                 [cmake, '--build', CMAKE_WORK]):
        say('running: cmake ' + ' '.join(step[1:]))
        if subprocess.run(step, env=env, cwd=HERE).returncode != 0:
            say('CMake failed - its own output above says why.')
            return 1, 'the Windows program was not made: CMake failed, see its output above.'
    try:
        put_together()
    except PermissionError as error:
        say('%s cannot be replaced: close the program that has it open, then build again.' % shown(error.filename))
        return 1, 'the Windows program was built, but its folder could not be filled: see above.'
    archive = pack()
    say('built in %.0f seconds.' % (time.perf_counter() - started))
    return 0, 'the Windows program is %s, and packed as %s.' % (os.path.join(shown(PROGRAM_FOLDER), EXE), shown(archive))


def program_files() -> list:
    """[(where it is now, its name in the program's folder), ...] of what the program is shipped with."""
    made = os.path.join(CMAKE_WORK, 'bin')
    return [(os.path.join(folder, name), os.path.relpath(os.path.join(folder, name), made))
            for folder, _folders, files in os.walk(made) for name in sorted(files)
            if name == EXE or not name.endswith('.exe')] + [  # one from before the program was renamed can be left
        (os.path.join(HERE, name), name) for name in SIDE_FILES]


def put_together() -> None:
    """The program and what it needs, in one folder.  A settings file of yours in there is left alone."""
    for source, name in program_files():
        target = os.path.join(PROGRAM_FOLDER, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(source, target)


def pack() -> str:
    """The zip of a release, holding what the build made and nothing that came into the folder later."""
    os.makedirs(OUTPUT, exist_ok=True)
    archive = os.path.join(OUTPUT, 'RemoteCompanion-windows-x64-%s.zip' % version())
    with zipfile.ZipFile(archive + '.new', 'w', zipfile.ZIP_DEFLATED) as zf:
        for source, name in program_files():
            zf.write(source, name.replace(os.sep, '/'))
    os.replace(archive + '.new', archive)
    return archive


# --- the Android app ---------------------------------------------------------------------------------

def apk_path(signed: bool) -> str:
    return os.path.join(OUTPUT, 'RemoteCompanion-%s%s.apk' % (version(), '' if signed else '-TEST'))


def find_java() -> str:
    """The folder of the Java to build with: JAVA_HOME, or else the PATH's, or else the newest one installed."""
    java = 'java.exe' if WINDOWS else 'java'
    home = user_setting('JAVA_HOME')
    if home and os.path.isfile(os.path.join(home, 'bin', java)):
        return home
    installed = []
    for base in (os.environ.get('ProgramFiles', ''),):
        for maker in ('Eclipse Adoptium', 'Java', 'Microsoft', 'Android'):
            installed += glob.glob(os.path.join(glob.escape(base), maker, 'jdk*')) if base else []
    installed = [folder for folder in installed if java_major(folder) >= JAVA_OLDEST]
    on_path = shutil.which('java')
    if on_path:
        folder = os.path.dirname(os.path.dirname(os.path.realpath(on_path)))
        # the PATH may lead to a copy of java.exe alone, which Gradle cannot use as JAVA_HOME
        if os.path.isfile(os.path.join(folder, 'bin', java)) and java_major(folder) >= JAVA_OLDEST:
            return folder
    return max(installed, key=java_major, default='')


def java_major(folder: str) -> int:
    """21 for "21.0.5"; 0 when the folder has no Java that answers."""
    said = output_of([os.path.join(folder, 'bin', 'java'), '-version'])
    found = re.search(r'version "(\d+)', said)
    return int(found.group(1)) if found else 0


def find_sdk() -> str:
    home = user_setting('ANDROID_HOME')
    return home if home and os.path.isdir(home) else ANDROID_TOOLS if os.path.isdir(ANDROID_TOOLS) else ''


def find_gradle(sdk: str) -> str:
    """Gradle, the version GRADLE names and no other: unpacked beside the Android SDK as README.md says, or else on
    the PATH.  '' when it is in neither."""
    for tools in (sdk, ANDROID_TOOLS):
        unpacked = os.path.join(tools, 'Gradle', 'gradle-' + GRADLE, 'bin', 'gradle.bat' if WINDOWS else 'gradle')
        if tools and os.path.isfile(unpacked):
            return unpacked
    on_path = shutil.which('gradle')
    if on_path and re.search(r'^Gradle %s\s*$' % re.escape(GRADLE), output_of([on_path, '--version']), re.M):
        return on_path
    return ''


def remembered_key() -> tuple[str, str]:
    """The key to offer: the file ANDROID_KEYSTORE names, or else the only one in the Keys folder; or '' and why
    there is none."""
    path = user_setting('ANDROID_KEYSTORE')
    if path:
        return (path, '') if os.path.isfile(path) else ('', 'ANDROID_KEYSTORE names %s, which is not there' % path)
    keys = sorted(glob.glob(os.path.join(KEYS, '*.p12')) + glob.glob(os.path.join(KEYS, '*.jks')))
    if len(keys) == 1:
        return keys[0], ''
    if keys:
        return '', 'there are %d keys in %s, and ANDROID_KEYSTORE chooses none of them' % (len(keys), KEYS)
    return '', 'there is no signing key'


def release_key(given: str) -> tuple[str, str]:
    if given:
        return (os.path.abspath(given), '') if os.path.isfile(given) else ('', 'there is no key at %s' % given)
    return remembered_key()


def key_alias(java: str, key: str, password: str) -> str:
    """The name of the key inside its file, or '' when the password does not open it.  keytool takes the password
    from the environment, so it is on no command line and in no output."""
    env = dict(os.environ, **{KEYS_PASSWORD: password, 'JAVA_TOOL_OPTIONS': '-Duser.language=en'})
    said = output_of([os.path.join(java, 'bin', 'keytool'), '-list', '-keystore', key, '-storepass:env',
                      KEYS_PASSWORD], env)
    found = re.search(r'^(.+?), .*PrivateKeyEntry', said, re.M)
    return found.group(1) if found else ''


def android_plan(test: bool, given: str) -> tuple[list, dict, str, str]:
    """What would stop the Android build, in plain words, the environment to build in, the Gradle to build with,
    and the key's path."""
    found = folder_problem()
    if WINDOWS and len(HERE) > LONGEST_PATH:
        found.append('the path of the project is too long: it has %d characters, and the app can be built with %d at '
                     'most, so move it to a shorter one' % (len(HERE), LONGEST_PATH))
    env = dict(os.environ)
    java, sdk = find_java(), find_sdk()
    if java:
        env['JAVA_HOME'] = java
    else:
        found.append('there is no Java %d or later: install a JDK' % JAVA_OLDEST)
    if not sdk:
        found.append('the Android SDK is not there: unpack its command-line tools as README.md says, and set '
                     'ANDROID_HOME to its folder')
    else:
        env['ANDROID_HOME'] = sdk
        absent = [part for part in SDK_PARTS if not os.path.isdir(os.path.join(sdk, *part.split(';')))]
        if absent:
            found.append('the Android SDK in %s has no %s: get %s with sdkmanager, as README.md says'
                         % (sdk, ', '.join(absent), 'it' if len(absent) == 1 else 'them'))
    gradle = find_gradle(sdk)
    if not gradle:
        found.append('Gradle %s is not there: unpack it in %s, as README.md says'
                     % (GRADLE, os.path.join(sdk or ANDROID_TOOLS, 'Gradle')))
    for name in ('KEYSTORE_FILE', 'KEYSTORE_PASSWORD', 'KEY_ALIAS', 'KEY_PASSWORD'):
        env.pop(name, None)                             # what android/app/build.gradle.kts signs with
    if test:
        return found, env, gradle, ''
    key, no_key = release_key(given)
    if not key:
        found.append('%s: make one as README.md says, or make a test build' % no_key)
        return found, env, gradle, ''
    password = user_setting(KEYS_PASSWORD)
    alias = key_alias(java, key, password) if java and password else ''
    if not password:
        found.append('%s is not set: it holds the password of the key' % KEYS_PASSWORD)
    elif java and not alias:
        found.append('the password in %s does not open %s: set the right one, or choose the right key'
                     % (KEYS_PASSWORD, key))
    env.update(KEYSTORE_FILE=key, KEYSTORE_PASSWORD=password, KEY_ALIAS=alias, KEY_PASSWORD=password)
    return found, env, gradle, key


def build_android(test: bool, given: str) -> tuple[int, str]:
    """Build the app with Gradle and put it in Output.  Returns the exit status and the line for the summary."""
    say('building the Android app ...')
    found, env, gradle, key = android_plan(test, given)
    if found:
        say('it cannot be built:')
        for problem in found:
            say('  ' + problem)
        return 2, 'the Android app was not made: %s.' % '; '.join(p.split(': ')[0] for p in found)
    say('  signing it with %s.' % key if key else
        "  a test build, signed with this computer's own key: it cannot go over an app signed with yours.")
    task, kind = ('assembleRelease', 'release') if key else ('assembleDebug', 'debug')
    made = os.path.join(ANDROID, 'app', 'build', 'outputs', 'apk', kind)
    for old in glob.glob(os.path.join(glob.escape(made), '*.apk')):
        os.remove(old)                                  # so that what is found below is this build's
    # the configuration cache would keep the password in a file, so a signed build goes without it
    cmd = [gradle, task, '--console=plain', '--no-configuration-cache']
    say('running: Gradle %s, %s, in android.  The first build downloads the libraries and takes several minutes.'
        % (GRADLE, task))
    started = time.perf_counter()
    try:
        failed = subprocess.run(cmd, cwd=ANDROID, env=env).returncode != 0
    except OSError as error:
        say('Gradle would not start: %s' % error)
        failed = True
    apks = glob.glob(os.path.join(glob.escape(made), '*.apk'))
    if failed or len(apks) != 1:
        say('Gradle failed - its own output above says why.' if failed else 'Gradle finished, but left no app.')
        return 1, 'the Android app was not made: Gradle failed, see its output above.'
    os.makedirs(OUTPUT, exist_ok=True)
    apk = apk_path(bool(key))
    shutil.copyfile(apks[0], apk + '.new')
    os.replace(apk + '.new', apk)
    say('built in %.0f seconds, %.1f MB.' % (time.perf_counter() - started, os.path.getsize(apk) / (1 << 20)))
    return 0, 'the Android app is %s.' % shown(apk)


# --- the phone ---------------------------------------------------------------------------------------

def list_phones(adb: str) -> list:
    """[(serial, state, name), ...] of the phones plugged in."""
    phones = []
    for line in output_of([adb, 'devices', '-l']).splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2:
            model = next((part[6:].replace('_', ' ') for part in parts if part.startswith('model:')), parts[0])
            phones.append((parts[0], parts[1], model))
    return phones


def find_phones(adb: str) -> tuple[list, str]:
    """The phones that are ready, or [] and why there is none.  After its cable came loose for a moment, adb can go on
    without seeing a phone that is plugged in, until it is started again: that is done here once."""
    for again in (False, True):
        if again:
            say('  no phone yet: starting adb again.')
            output_of([adb, 'kill-server'])
        until = time.monotonic() + (8 if again else 3)
        while True:
            phones = list_phones(adb)
            ready = [phone for phone in phones if phone[1] == 'device']
            if ready or time.monotonic() > until:
                break
            time.sleep(0.5)
        if ready:
            return ready, ''
        if any(state == 'unauthorized' for _serial, state, _name in phones):
            return [], 'the phone asks whether to allow USB debugging; allow it there, then try again'
    return [], 'none is connected with USB debugging on'


def choose_phone(phones: list) -> tuple | None:
    if len(phones) == 1:
        return phones[0]
    for number, (serial, _state, name) in enumerate(phones, 1):
        say('  %d. %s, %s' % (number, name, serial))
    answer = ask('Type the number of the phone, or press Enter for none: ')
    return phones[int(answer) - 1] if answer.isdigit() and 1 <= int(answer) <= len(phones) else None


def install() -> tuple[int, str]:
    """Put the signed app of this version on a phone."""
    if not version():
        return 2, 'nothing was put on a phone: %s.' % version_problem()[0]
    apk = apk_path(True)
    if not os.path.isfile(apk):
        return 2, 'nothing was put on a phone: %s is not there, so build it first.' % shown(apk)
    adb = os.path.join(find_sdk(), 'platform-tools', 'adb.exe' if WINDOWS else 'adb')
    if not os.path.isfile(adb):
        return 2, 'nothing was put on a phone: the Android SDK has no platform-tools.'
    say('looking for a phone ...')
    phones, why_none = find_phones(adb)
    if not phones:
        return 2, 'nothing was put on a phone: %s.' % why_none
    phone = choose_phone(phones)
    if not phone:
        return 0, 'nothing was put on a phone.'
    serial, _state, name = phone
    say('putting %s on the %s ...' % (os.path.basename(apk), name))
    put = [adb, '-s', serial, 'install', '-r', apk]
    run = subprocess.run(put, capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    if 'INSTALL_FAILED_UPDATE_INCOMPATIBLE' in run.stdout + run.stderr:
        say('The %s has this app from someone else, or a test build: it is signed with another key, and Android does '
            'not put yours over it.' % name)
        say('It has to be uninstalled first.  Its profiles and settings are lost with it: export the configuration in '
            "the app's Settings to keep the profiles.  Keyboard capture has to be enabled again afterwards.")
        if ask('Type yes to uninstall it now, or press Enter to leave it: ').lower() != 'yes':
            return 0, 'the app on the %s was left as it is.' % name
        subprocess.run([adb, '-s', serial, 'uninstall', PACKAGE], stdin=subprocess.DEVNULL)
        run = subprocess.run(put, capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    if run.returncode != 0 or 'Success' not in run.stdout:
        say((run.stdout + run.stderr).strip())
        return 1, 'the app was not put on the %s: see above.' % name
    return 0, 'the app is on the %s.' % name


# --- what is asked for -------------------------------------------------------------------------------

def ask(question: str) -> str:
    try:
        return input(question).strip().strip('"')
    except EOFError:
        return ''


def ask_key() -> str:
    """The menu's question before a signed build: Enter for the key offered, or the path to another."""
    offered, why = remembered_key()
    say('Where is your signing key?')
    while True:
        typed = ask('Press Enter for %s, or type the path to another: ' % offered if offered else
                    'Type its path, or press Enter to go on without one (%s): ' % why)
        if not typed or os.path.isfile(typed):
            return typed or offered
        say('There is no file at %s.' % typed)


def dry_run(given: str) -> int:
    """Says what a build would do and what is missing for it.  Builds, downloads and changes nothing."""
    say(version_said())
    windows_found, _env = windows_plan()
    android_found, _env, _gradle, key = android_plan(False, given)
    for title, found, would in (
            ('The Windows program', windows_found,
             'would be built into %s and packed into %s.' % (shown(PROGRAM_FOLDER), shown(OUTPUT))),
            ('The Android app', android_found,
             'would be signed with %s and put in %s.' % (key, shown(apk_path(True))))):
        say()
        if found:
            say('%s could not be built:' % title)
            for problem in found:
                say('  ' + problem)
        else:
            say('%s %s' % (title, would))
    return 0


def main(argv: list | None = None) -> int:
    parser = argparse.ArgumentParser(prog='compiler.py', description='build RemoteCompanion')
    what = parser.add_mutually_exclusive_group(required=True)
    what.add_argument('--all', action='store_true', help='the Windows program and the Android app')
    what.add_argument('--windows', action='store_true', help='the Windows program alone')
    what.add_argument('--android', action='store_true', help='the Android app alone, signed with your key')
    what.add_argument('--phone', action='store_true', help='the Android app, then put it on a phone')
    what.add_argument('--install', action='store_true', help='put the newest signed app on a phone, without building')
    what.add_argument('--test', action='store_true', help="a test build of the app, with this computer's own key")
    what.add_argument('--dry-run', action='store_true', help='say what a build would do, build nothing')
    parser.add_argument('--key', metavar='PATH', default='', help='sign the app with the key at PATH')
    args = parser.parse_args(argv)
    if args.dry_run:
        return dry_run(args.key)
    if not args.install:
        make_version()
    done = []
    if args.all or args.windows:
        done.append(build_windows())
        say()
    if args.all or args.android or args.phone or args.test:
        done.append(build_android(args.test, args.key))
        say()
    if args.install or (args.phone and done[-1][0] == 0):
        done.append(install())
        say()
    for _status, line in done:                          # last, so it is what is left to hear
        say(line[0].upper() + line[1:])
    return max(status for status, _line in done)


MENU = (
    ('Build the Windows program and the Android app', '--all'),
    ('Build the Windows program alone', '--windows'),
    ('Build the Android app alone', '--android'),
    ('Build the Android app and put it on a phone', '--phone'),
    ('Put the newest built app on a phone, without building', '--install'),
    ("Make a test build of the Android app, signed with this computer's own key", '--test'),
    ('Show what a build would do and what is missing for it, without building anything', '--dry-run'),
)


def menu() -> list | None:
    """Ask what to build.  Returns the flags for it, or None to quit."""
    say('RemoteCompanion compiler.  ' + version_said())
    say()
    for number, (text, _flag) in enumerate(MENU, 1):
        say('  %d. %s' % (number, text))
    say('  0. Quit')
    say()
    while True:
        try:
            choice = input('Type a number and press Enter: ').strip()
        except EOFError:
            return None
        if choice == '0':
            return None
        if choice.isdigit() and 1 <= int(choice) <= len(MENU):
            text, flag = MENU[int(choice) - 1]
            say('%s.' % text)
            say()
            key = ask_key() if flag in ('--all', '--android', '--phone') else ''
            return [flag] + (['--key', key] if key else [])
        say('There is no choice "%s". Type a number from 0 to %d.' % (choice, len(MENU)))


def run() -> int:
    """With flags it does what they say.  Without any it opens the menu, and without a keyboard to answer the menu
    it builds nothing: a program that runs this file by mistake must not get an app signed with your key."""
    if len(sys.argv) > 1:
        return main(sys.argv[1:])
    if not sys.stdin.isatty():
        say(__doc__.strip())
        return 2
    chosen = menu()
    if chosen is None:
        return 0
    try:
        return main(chosen)
    finally:
        say()
        ask('Finished. Press Enter to close this window.')


if __name__ == '__main__':
    sys.exit(run())
