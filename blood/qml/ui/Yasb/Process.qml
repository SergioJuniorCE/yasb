import QtQuick

// Runs a command line through cmd.exe, out of sight. What it prints is not read.
QtObject {
    property string command: ""
    function run() { if (command.trim()) Blood.send("run " + command) }
}
