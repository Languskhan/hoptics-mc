Hoptics (beta), from the CardputerZero Store - MeshCore on the M5Stack Cardputer Zero

Needs the Cap LoRa-1262 with its antenna on. Power the Zero off before you fit or remove it.

First time   More > Radio > Preset: set your region before you send.
Close        ctrl+Q (or hold ESC for 3 seconds). The radio is on only while Hoptics is open, so nothing is received while it's closed.
Brightness   fn+U / fn+I
Phone app    connect the MeshCore app to this Zero's IP address, port 5001.
TV           ctrl+D turns the dashboard on a TV on or off. If the Pi desktop has the TV, first run
             sudo systemctl stop lightdm   (it comes back at the next restart), then open Hoptics again.
Update       from the Store.
More tools   QR scan:        sudo apt install rpicam-apps zbar-tools
             Field flasher:  sudo apt install esptool      builds go in ~/hoptics-firmware

"MeshZero is using the LoRa cap": only one program can drive it. The Ground0 home screen hands it over by itself. From
the stock home screen, in a terminal, sudo systemctl stop meshzero, then open
Hoptics again (sudo systemctl disable --now meshzero keeps it off after a restart).

Your settings: ~/.config/hoptics/hoptics.env      Your data: ~/.local/share/hoptics (removing Hoptics keeps it)
Logs: ~/.local/share/hoptics/hoptics.log and radio.log
All the keys and pages: https://github.com/Languskhan/hoptics-mc
