#!/bin/sh
# port/macos/app/launch.sh: what "Halo 2 Enhanced.app" does when opened (port/macos/bundle.py puts it in Resources). It asks
# for the player's own game folder the first time, then runs the loader and tells the player if that fails.
#   --choose-folder   forget the remembered folder and ask again
#   --options         show the options window, also where the player has switched it off
# For tests: HALO2_APP_SUPPORT (another folder for saves and logs), HALO2_APP_CHOOSER and HALO2_APP_MESSAGE (programs
# in place of the two dialogs), HALO2_APP_OPTIONS (in place of the options window; empty: none), HALO2_APP_LOADER (in
# place of the loader).
contents=$(cd "$(dirname "$0")/.." && pwd) || exit 70
support=${HALO2_APP_SUPPORT:-$HOME/Library/Application Support/Halo 2 Enhanced}
# the folder of "Halo 2 Port", the build without enhancements. It is only read
plain=${HALO2_APP_PLAIN-$HOME/Library/Application Support/Halo 2 Port}
loader=${HALO2_APP_LOADER:-$contents/MacOS/loader}
remembered=$support/game-folder
log=$support/logs/halo2.log

# prints the folder chosen; fails when the player cancels
choose() {
    if [ -n "${HALO2_APP_CHOOSER:-}" ]; then
        "$HALO2_APP_CHOOSER" "$1"
    else
        # (one dialog cannot offer both a file and a folder)
        /usr/bin/osascript -e 'on run argv' -e 'activate' \
            -e 'set chosenButton to button returned of (display dialog (item 1 of argv) with title "Halo 2 Enhanced" buttons {"Cancel", "A folder", "A disc image (ISO)"} default button 3 cancel button 1)' \
            -e 'if chosenButton is "A folder" then return POSIX path of (choose folder with prompt "The folder with the maps folder and default.xbe")' \
            -e 'return POSIX path of (choose file with prompt "Your Xbox disc image of the game")' -e 'end run' "$1"
    fi
}

# a message; with a second word, a button that shows that file in Finder. It also goes to the log's folder, for where
# no dialog can be shown
tell_player() {
    printf '%s\n' "$1" >>"$support/logs/dialog.log"
    if [ -n "${HALO2_APP_MESSAGE:-}" ]; then
        "$HALO2_APP_MESSAGE" "$@"
        return
    fi
    buttons='{"OK"}'
    [ -n "${2:-}" ] && buttons='{"Show Log", "OK"}'
    answer=$(/usr/bin/osascript -e 'on run argv' -e 'activate' \
        -e "return button returned of (display dialog (item 1 of argv) with title \"Halo 2 Enhanced\" buttons $buttons default button \"OK\" with icon caution)" \
        -e 'end run' "$1" 2>>"$support/logs/dialog.log")
    [ "$answer" = "Show Log" ] && /usr/bin/open -R "$2"
}

# why a folder cannot be used; nothing when it can
wrong_with() {
    if [ ! -d "$1" ]; then
        echo "The folder is not there."
    elif ! ls "$1" >/dev/null 2>&1; then
        echo "The folder cannot be read. macOS may have refused access: see System Settings, Privacy & Security, Files and Folders."
    elif [ ! -d "$1/maps" ]; then
        echo "It has no maps folder in it."
    elif [ ! -f "$1/default.xbe" ]; then
        echo "It has no file default.xbe in it."
    fi
}

# The first start: the saves of "Halo 2 Port" are copied, and its game folder is used. From then on the two are apart, so
# that nothing chosen here reaches the build that keeps to the console
if [ ! -d "$support" ] && [ -n "$plain" ] && [ -d "$plain/saves" ]; then
    rm -rf "$support.part"
    if mkdir -p "$support.part" && cp -Rp "$plain/saves" "$support.part/saves"; then
        [ -f "$plain/game-folder" ] && cp -p "$plain/game-folder" "$support.part/game-folder"
        mv "$support.part" "$support"
    else
        rm -rf "$support.part"
    fi
fi
mkdir -p "$support/saves" "$support/logs" || {
    tell_player "Halo 2 Enhanced cannot make its folder: $support"
    exit 1
}
ask_options=
case ${1:-} in
--choose-folder) rm -f "$remembered" ;;
--options) ask_options=1 ;;
esac

folder=
[ -f "$remembered" ] && folder=$(cat "$remembered")
if [ -n "$folder" ]; then
    why=$(wrong_with "$folder")
    if [ -n "$why" ]; then
        tell_player "The game folder used before cannot be used: $folder

$why

Choose it again."
        folder=
    fi
fi
while [ -z "$folder" ]; do
    if ! folder=$(choose "Where is your own copy of the game? Pick its disc image, or a folder that holds the maps folder and default.xbe." \
        2>"$support/logs/chooser.log"); then
        # -128: the player pressed Cancel
        grep -q -- '-128' "$support/logs/chooser.log" && exit 0
        tell_player "Halo 2 Enhanced could not ask for the game folder.

$(tail -n 3 "$support/logs/chooser.log" | cut -c 1-300)"
        exit 1
    fi
    folder=${folder%/}
    [ -n "$folder" ] || exit 0
    # a folder that only holds the disc image (Downloads, say): take the image
    if [ -d "$folder" ] && [ ! -d "$folder/maps" ] &&
        [ "$(find "$folder" -maxdepth 1 -type f -iname '*.iso' 2>/dev/null | grep -c .)" = 1 ]; then
        folder=$(find "$folder" -maxdepth 1 -type f -iname '*.iso')
    fi
    # a disc image: copy the game out of it once, into the app's own folder
    if [ -f "$folder" ]; then
        rm -rf "$support/game.part"
        printf '%s\n' "Copying the game out of $folder" >>"$support/logs/dialog.log"
        [ -n "${HALO2_APP_MESSAGE:-}" ] || /usr/bin/osascript -e 'display notification "This takes a minute or two. The game starts when it is done." with title "Halo 2 Enhanced: copying your disc image"' >/dev/null 2>&1
        if "$contents/MacOS/xiso" "$folder" "$support/game.part" >"$support/logs/xiso.log" 2>&1; then
            rm -rf "$support/game"
            mv "$support/game.part" "$support/game"
            folder=$support/game
        else
            rm -rf "$support/game.part"
            tell_player "That disc image could not be read: $folder

$(tail -n 1 "$support/logs/xiso.log" | cut -c 1-300)"
            folder=
            continue
        fi
    fi
    why=$(wrong_with "$folder")
    if [ -n "$why" ]; then
        tell_player "That folder cannot be used: $folder

$why"
        folder=
    else
        printf '%s\n' "$folder" >"$remembered"
    fi
done

# the player's own settings, one NAME=VALUE a line (the Mac build does not read the port's settings.txt yet)
options=$support/options.txt
if [ ! -f "$options" ]; then
    cat >"$options" <<'END'
# Settings for Halo 2 Enhanced: take the # off a line to use it. They count from the next start.
# Full screen from the start (in the game: Option+Return, or F11):
# HALO2_PORT_WINDOW_FULLSCREEN=1
# The window's size in multiples of the game's picture, 1 to 16, or auto:
# HALO2_PORT_WINDOW_SCALE=2
# The keyboard and each gamepad a player of its own:
# HALO2_PORT_WINDOW_PLAYER=
END
fi
# the options window (options.m), which changes that file. Without one the file counts as it is
window=${HALO2_APP_OPTIONS-$contents/MacOS/options}
if [ -n "$window" ] && [ -x "$window" ] &&
    { [ -n "$ask_options" ] || ! grep -q '^HALO2_PORT_ASK_OPTIONS=0' "$options"; }; then
    "$window" "$options" 2>>"$support/logs/dialog.log"
    case $? in
    0) ;;
    1) exit 0 ;; # the player quit
    *) echo "The options window failed; the game starts with the options as they are." >>"$support/logs/dialog.log" ;;
    esac
fi

# With the preset "OG Xbox" the game is the console's, whatever else the file says: these settings change its picture or
# its play and are left out (port/runtime/settings_table.h says why each is a choice of the player's). The wide picture
# is not among them, as the console had that setting too.
not_the_consoles=
if [ "$(sed -n 's/^HALO2_PORT_PRESET=\([a-z]*\).*/\1/p' "$options" | tail -n 1)" = xbox ]; then
    not_the_consoles=' HALO2_PORT_PICTURE HALO2_PORT_PICTURE_SCALE HALO2_PORT_FRAME_RATE HALO2_PORT_VULKAN_LIGHT
        HALO2_PORT_SPLIT_SCREEN_DETAIL HALO2_PORT_CAMPAIGN_PLAYERS HALO2_PORT_WINDOW_MOUSE_AIM
        HALO2_PORT_PIXEL_SPREAD HALO2_PORT_RASTER_HALF HALO2_PORT_WINDOW_FIT HALO2_PORT_FIELD_OF_VIEW HALO2_PORT_CHEATS
        HALO2_PORT_STENCIL_SHADOWS HALO2_PORT_MUZZLE_LIGHT HALO2_PORT_DRAW_DISTANCE '
fi
cr=$(printf '\r')
while IFS= read -r line || [ -n "$line" ]; do
    line=${line%"$cr"}
    case $line in
    HALO2_PORT_*=* | PORT_ONLINE_*=*)
        name=${line%%=*}
        case $name in *[!A-Z0-9_]*) continue ;; esac
        case $not_the_consoles in *[[:space:]]"$name"[[:space:]]*) continue ;; esac
        # the environment's own value counts before the file's
        eval "[ -n \"\${$name+set}\" ]" || export "$name=${line#*=}"
        ;;
    esac
done <"$options"

# the pause menu's rows for the field of view and the cheats, but not with the preset "OG Xbox"
[ -n "$not_the_consoles" ] || export HALO2_PORT_FIELD_OF_VIEW="${HALO2_PORT_FIELD_OF_VIEW-70}" HALO2_PORT_CHEATS="${HALO2_PORT_CHEATS-1}"

export HALO2_PORT_GRAPHICS="${HALO2_PORT_GRAPHICS:-vulkan}"
export HALO2_PORT_WINDOW="${HALO2_PORT_WINDOW-1}"
export HALO2_PORT_WINDOW_NEEDED="${HALO2_PORT_WINDOW_NEEDED-$HALO2_PORT_WINDOW}"
export HALO2_PORT_WINDOW_SCALE="${HALO2_PORT_WINDOW_SCALE-auto}"
export HALO2_PORT_WINDOW_PLAYER="${HALO2_PORT_WINDOW_PLAYER-first}"
# (macOS shows a picture in the middle of the display's refresh too, a line across it when the view turns)
export HALO2_PORT_WINDOW_VSYNC="${HALO2_PORT_WINDOW_VSYNC-1}"
export HALO2_PORT_SOUND_OUTPUT="${HALO2_PORT_SOUND_OUTPUT-coreaudio}"
[ -n "$HALO2_PORT_SOUND_OUTPUT" ] || unset HALO2_PORT_SOUND_OUTPUT
# the bundle's own libraries
export HALO2_PORT_WINDOW_LIBRARY="${HALO2_PORT_WINDOW_LIBRARY:-$contents/Frameworks/libSDL2-2.0.0.dylib}"
export HALO2_PORT_MACOS_VULKAN="${HALO2_PORT_MACOS_VULKAN:-$contents/Frameworks/libMoltenVK.dylib}"
export HALO2_PORT_MACOS_LIBRARIES="${HALO2_PORT_MACOS_LIBRARIES:-$contents/Frameworks}"
export HALO2_PORT_DRIVE_D="$folder" HALO2_PORT_XBE="$folder/default.xbe" HALO2_PORT_ROOT="$support/saves"

[ -f "$log" ] && mv -f "$log" "$support/logs/halo2.previous.log"
echo "Halo 2 Enhanced, $(date), macOS $(sw_vers -productVersion), game folder: $folder" >"$log"
cd "$support" || exit 70
"$loader" "$contents/Resources/game.elf" >>"$log" 2>&1 &
child=$!
asked_to_stop=
trap 'asked_to_stop=1; kill "$child" 2>/dev/null' TERM INT HUP
wait "$child"
status=$?
# (a signal ends the wait early)
while kill -0 "$child" 2>/dev/null; do
    wait "$child"
    status=$?
done
echo "ended with status $status" >>"$log"
if [ "$status" -ne 0 ] && [ -z "$asked_to_stop" ]; then
    said=$(grep -E '^(STOP:|window:|no window|port link:|dyld)' "$log" | tail -n 1 | cut -c 1-300)
    tell_player "The game stopped unexpectedly (status $status).
${said:+
$said
}
The log is at $log" "$log"
    exit "$status"
fi
exit 0
