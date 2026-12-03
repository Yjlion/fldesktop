#!/bin/sh
# Runs test_parental against a python-dbusmock AccountsService with
# malcontent's interfaces on a private bus: once answering, once refusing
# as polkit does for someone else's account.
# usage: parental-mock.sh <test_parental>   (FLD_TEST_PYTHON picks the python with dbusmock)
set -u
PY=${FLD_TEST_PYTHON:-python3}
command -v dbus-run-session >/dev/null 2>&1 || { echo "no dbus-run-session"; exit 77; }
"$PY" -c "import dbusmock" 2>/dev/null || { echo "python-dbusmock not installed"; exit 77; }
if [ -z "${FLD_IN_BUS:-}" ]; then
	FLD_IN_BUS=1 exec dbus-run-session -- "$0" "$@"
fi
NAME=org.freedesktop.Accounts
OBJ=/org/freedesktop/Accounts
USER=/org/freedesktop/Accounts/User1500
APP=com.endlessm.ParentalControls.AppFilter
LIM=com.endlessm.ParentalControls.SessionLimits
run() { # $1: allow | deny
	"$PY" -m dbusmock --session $NAME $OBJ $NAME >/dev/null 2>&1 &
	MOCK=$!
	for i in $(seq 1 50); do
		gdbus introspect --session -d $NAME -o $OBJ >/dev/null 2>&1 && break
		sleep 0.1
	done
	if [ "$1" = deny ]; then
		FIND="raise dbus.exceptions.DBusException('Not Authorized', name='org.freedesktop.Accounts.Error.PermissionDenied')"
	else
		FIND="ret = dbus.ObjectPath('$USER')"
	fi
	gdbus call --session -d $NAME -o $OBJ -m org.freedesktop.DBus.Mock.AddMethod $NAME FindUserById x o "$FIND" >/dev/null || exit 1
	gdbus call --session -d $NAME -o $OBJ -m org.freedesktop.DBus.Mock.AddObject $USER $APP \
		"{'AppFilter': <(false, ['app/org.example.Game/x86_64/stable', '/usr/bin/sh'])>, \
		  'OarsFilter': <('oars-1.1', {'violence-bloodshed': 'mild'})>, \
		  'AllowUserInstallation': <true>, 'AllowSystemInstallation': <false>}" '[]' >/dev/null || exit 1
	gdbus call --session -d $NAME -o $USER -m org.freedesktop.DBus.Mock.AddProperties $LIM \
		"{'LimitType': <uint32 1>, 'DailySchedule': <(uint32 28800, uint32 72000)>}" >/dev/null || exit 1
	FLD_MCT_MOCK=$1 FLD_MCT_BUS=session "$TEST"
	RC=$?
	kill $MOCK 2>/dev/null
	wait $MOCK 2>/dev/null
	return $RC
}
TEST=$1
run allow || exit 1
run deny || exit 1
