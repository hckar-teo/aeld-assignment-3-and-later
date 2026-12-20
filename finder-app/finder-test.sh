#!/bin/sh
# Tester script for assignment 1 and assignment 2
# Author: Siddhant Jajoo

set -e
set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ "${DEBUG:-0}" = "1" ]; then
	set -x
fi

on_exit()
{
	status=$?
	if [ "$status" -ne 0 ]; then
		echo "finder-test.sh failed with exit status $status" >&2
	fi
	exit "$status"
}

trap on_exit EXIT

NUMFILES=10
WRITESTR=AELD_IS_FUN
WRITEDIR=/tmp/aeld-data
CONFIG_DIR=/etc/finder-app/conf
if [ ! -d "$CONFIG_DIR" ]; then
	CONFIG_DIR="$SCRIPT_DIR/conf"
fi

username=$(cat "$CONFIG_DIR/username.txt")

if [ $# -lt 3 ]
then
	echo "Using default value ${WRITESTR} for string to write"
	if [ $# -lt 1 ]
	then
		echo "Using default value ${NUMFILES} for number of files to write"
	else
		NUMFILES=$1
	fi	
else
	NUMFILES=$1
	WRITESTR=$2
	WRITEDIR=/tmp/aeld-data/$3
fi

MATCHSTR="The number of files are ${NUMFILES} and the number of matching lines are ${NUMFILES}"

echo "Writing ${NUMFILES} files containing string ${WRITESTR} to ${WRITEDIR}"

rm -rf "${WRITEDIR}"

# create $WRITEDIR if not assignment1
assignment=$(cat "$CONFIG_DIR/assignment.txt")

if [ "$assignment" != 'assignment1' ]
then
	mkdir -p "$WRITEDIR"

	#The WRITEDIR is in quotes because if the directory path consists of spaces, then variable substitution will consider it as multiple argument.
	#The quotes signify that the entire string in WRITEDIR is a single string.
	#This issue can also be resolved by using double square brackets i.e [[ ]] instead of using quotes.
	if [ -d "$WRITEDIR" ]
	then
		echo "$WRITEDIR created"
	else
		exit 1
	fi
fi

if ! WRITER=$(command -v writer); then
	echo "writer utility not found" >&2
	exit 1
fi

if ! command -v finder.sh >/dev/null 2>&1; then
	echo "finder.sh utility not found" >&2
	exit 1
fi

i=1
while [ "$i" -le "$NUMFILES" ]
do
	"$WRITER" -f "$WRITEDIR/${username}$i.txt" -t "$WRITESTR"
	i=$((i + 1))
done

OUTPUTSTRING=$(finder.sh "$WRITEDIR" "$WRITESTR")
printf '%s\n' "$OUTPUTSTRING" > /tmp/assignment4-result.txt

# remove temporary directories
rm -rf /tmp/aeld-data

if printf '%s\n' "$OUTPUTSTRING" | grep -Fq "$MATCHSTR"; then
	echo "success"
	exit 0
else
	echo "failed: expected  ${MATCHSTR} in ${OUTPUTSTRING} but instead found"
	exit 1
fi
