import QtQuick

QtObject {
    function format(zone, pattern, locale) {
        const date = new Date()
        if (zone === "UTC" || zone === "Etc/UTC")
            date.setMinutes(date.getMinutes() + date.getTimezoneOffset())
        return date.toLocaleString(locale ? Qt.locale(locale) : Qt.locale(), pattern)
    }
}
