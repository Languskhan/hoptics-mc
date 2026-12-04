Hoptics Zero 0.2 (beta) - Hoptics-MC on the M5Stack Cardputer Zero

Needs: the MeshCoreRPI companion running on the Zero (raspberrypimc-companion, TCP port 5000).

Install:  tar xzf hoptics-zero.tar.gz && cd hoptics-zero && sudo ./install.sh

Keys
  Fn + ; . , /    up, down, left, right          Enter  select / send
  Esc             back                           Tab    next item
  Alt + 1..6      Home, Map, Live, Nodes, Chats, More
  Ctrl + P        Public channel, ready to type
  Ctrl + A        zero-hop advert      Ctrl + Shift + A   flood advert
  Fn + U / I      brightness down / up

Two radios at once: plug a MeshCore companion board into USB, then add to /etc/hoptics-zero/hoptics-zero.env:
  HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000 --radio usb0=serial:/dev/ttyACM0
Its packets show in the Live tab next to the cap's.

Offline map: copy map tiles to /var/lib/hoptics-zero/tiles/<zoom>/<x>/<y>.png (owned by the hoptics user).

Phone app: connect the MeshCore app to this Zero's IP address, port 5001 (not 5000). Hoptics passes its commands
to the radio and the answers back, so the app and the screens use the radio at the same time. Messages the app
fetches show on the screen too. Off: remove --app-port 5001 --app-lan from /etc/hoptics-zero/hoptics-zero.env.

GPS: read from the cap's GPS on /dev/serial0 (the map shows where you are once it has a fix).
Packet log: every packet heard, one line each, in /var/lib/hoptics-zero/packets/<date>.jsonl (30 days kept).
