#!/bin/sh
# touchpad.sh <program>: runs it on an x server of its own, with a touchpad that the program moves over a socket and a screen that
# nobody sees. ends with 77 where there's none (debian's xserver-xorg-core and xserver-xorg-video-dummy)
folder=$(mktemp -d "${TMPDIR:-/tmp}/celosui_XXXXXX")
cat > "$folder/xorg.conf" <<END
Section "ServerFlags"
    Option "AutoAddDevices" "false"
    Option "AutoEnableDevices" "false"
    Option "DontVTSwitch" "true"
EndSection
Section "InputDevice"
    Identifier "touchpad"
    Driver "inputtest"
    Option "SocketPath" "$folder/touchpad"
    Option "DeviceType" "Pointer"
EndSection
Section "InputDevice"
    Identifier "keys"
    Driver "inputtest"
    Option "SocketPath" "$folder/keys"
    Option "DeviceType" "Keyboard"
EndSection
Section "Device"
    Identifier "card"
    Driver "dummy"
    VideoRam 32768
EndSection
Section "Monitor"
    Identifier "monitor"
    HorizSync 5.0-1000.0
    VertRefresh 5.0-200.0
    Modeline "1280x800" 60 1280 1312 1424 1456 800 803 809 831
EndSection
Section "Screen"
    Identifier "screen"
    Device "card"
    Monitor "monitor"
    DefaultDepth 24
    SubSection "Display"
        Depth 24
        Modes "1280x800"
    EndSubSection
EndSection
Section "ServerLayout"
    Identifier "layout"
    Screen "screen"
    InputDevice "touchpad" "CorePointer"
    InputDevice "keys" "CoreKeyboard"
EndSection
END
/usr/lib/xorg/Xorg -displayfd 3 -config "$folder/xorg.conf" -logfile "$folder/log" -noreset -novtswitch -sharevts -nolisten tcp 3> "$folder/display" > "$folder/said" 2>&1 &
server=$!
for try in $(seq 100); do
    [ -s "$folder/display" ] && [ -S "$folder/touchpad" ] && break
    kill -0 $server 2> /dev/null || break
    sleep 0.1
done
if [ -s "$folder/display" ]; then
    DISPLAY=:$(cat "$folder/display") "$@" "$folder/touchpad"
    ended=$?
else
    echo "xorg didn't start, skipped"
    grep "(EE)" "$folder/log" "$folder/said"
    ended=77
fi
kill $server 2> /dev/null
wait $server 2> /dev/null
rm -rf "$folder"
exit $ended
