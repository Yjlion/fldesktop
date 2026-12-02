#!/bin/sh
# Runs test_firewall against a python-dbusmock firewalld on a private bus:
# once answering, once refusing every read as polkit does when the system's
# policy wants an administrator.
# usage: firewall-mock.sh <test_firewall>   (FLD_TEST_PYTHON picks the python with dbusmock)
set -u
PY=${FLD_TEST_PYTHON:-python3}
command -v dbus-run-session >/dev/null 2>&1 || { echo "no dbus-run-session"; exit 77; }
"$PY" -c "import dbusmock" 2>/dev/null || { echo "python-dbusmock not installed"; exit 77; }
if [ -z "${FLD_IN_BUS:-}" ]; then
	FLD_IN_BUS=1 exec dbus-run-session -- "$0" "$@"
fi
NAME=org.fedoraproject.FirewallD1
OBJ=/org/fedoraproject/FirewallD1
run() { # $1: allow | deny
	"$PY" -m dbusmock --session $NAME $OBJ $NAME >/dev/null 2>&1 &
	MOCK=$!
	for i in $(seq 1 50); do
		gdbus introspect --session -d $NAME -o $OBJ >/dev/null 2>&1 && break
		sleep 0.1
	done
	if [ "$1" = deny ]; then
		R="raise dbus.exceptions.DBusException('Not Authorized', name='$NAME.NotAuthorizedException')"
		ZONES=$R; ZONE=$R; SERVICES=$R; SERVICE=$R; DEFAULT=$R; PANIC=$R
	else
		ZONES="ret = ['public', 'home']"
		ZONE="ret = {'short': 'Public', 'description': 'd', 'target': 'default', 'services': ['ssh'], 'interfaces': ['eth0']}"
		SERVICES="ret = ['ssh']"
		SERVICE="ret = {'short': 'SSH', 'description': 'Secure Shell', 'ports': [('22', 'tcp')]}"
		DEFAULT="ret = 'public'"
		PANIC="ret = False"
	fi
	M() { gdbus call --session -d $NAME -o $OBJ -m org.freedesktop.DBus.Mock.AddMethod "$@" >/dev/null || exit 1; }
	gdbus call --session -d $NAME -o $OBJ -m org.freedesktop.DBus.Mock.AddProperty $NAME version "<'2.3.0'>" >/dev/null
	gdbus call --session -d $NAME -o $OBJ -m org.freedesktop.DBus.Mock.AddProperty $NAME state "<'RUNNING'>" >/dev/null
	M $NAME listServices '' as "$SERVICES"
	M $NAME getServiceSettings2 s 'a{sv}' "$SERVICE"
	M $NAME getDefaultZone '' s "$DEFAULT"
	M $NAME queryPanicMode '' b "$PANIC"
	M $NAME.zone getZones '' as "$ZONES"
	M $NAME.zone getZoneSettings2 s 'a{sv}' "$ZONE"
	FLD_FW_MOCK=$1 FLD_FIREWALLD_BUS=session "$TEST"
	RC=$?
	kill $MOCK 2>/dev/null
	wait $MOCK 2>/dev/null
	return $RC
}
TEST=$1
run allow || exit 1
run deny || exit 1
