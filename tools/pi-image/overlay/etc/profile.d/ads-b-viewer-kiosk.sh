# Kiosk (ads-b-viewer): the first user's console session starts labwc, whose
# system autostart (/etc/xdg/labwc/autostart) runs the viewer. The kiosk
# follows uid 1000, so any Raspberry Pi Imager customization — a renamed or
# different first user — still comes to the map. The guard fires only on the
# autologin console: never from ssh, never under a session that already has
# a compositor.
if [ "$(id -u)" = 1000 ] && [ -z "${WAYLAND_DISPLAY:-}" ] && [ "$(tty)" = "/dev/tty1" ]; then
	# Keep HOME honest across a first-boot rename: the login environment is
	# set before the OS's first-boot machinery moves the home directory.
	kiosk_home=$(getent passwd 1000 | cut -d: -f6)
	if [ -n "$kiosk_home" ] && [ "$kiosk_home" != "$HOME" ]; then
		HOME=$kiosk_home
		export HOME
	fi
	exec labwc
fi
