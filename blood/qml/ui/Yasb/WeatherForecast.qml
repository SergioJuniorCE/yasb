import QtQuick
import "forecast.js" as Forecast

QtObject {
    id: root
    property string locationId: "weather"
    property string units: "metric"
    property int forecastDays: 7
    property int updateInterval: 3600000
    property bool hideDecimal: false
    property string timeFormat: "24h"

    property var feed: null
    readonly property var place: WeatherStore.places[locationId] ?? null
    readonly property var model: {
        if (!feed?.data || !place) return Forecast.empty(place)
        return Forecast.model(feed.data, place, {
            units: feed.units, days: feed.days, hideDecimal, timeFormat
        })
    }
    readonly property bool hasLocation: !!place
    readonly property var location: place ?? ({})
    readonly property bool loading: feed?.loading ?? false
    readonly property string error: feed?.error ?? ""
    readonly property date updated: new Date(feed?.data ? feed.fetchedAt : NaN)
    readonly property bool ready: model.days.length > 0
    readonly property var values: model.values
    readonly property string condition: model.condition
    readonly property var current: model.current
    readonly property var days: model.days
    readonly property var hours: model.hours
    readonly property var upcoming: model.upcoming
    readonly property var unitLabels: model.unitLabels

    readonly property var key: [locationId, units, forecastDays, updateInterval]
    onKeyChanged: Qt.callLater(join)
    Component.onCompleted: join()
    Component.onDestruction: if (feed) --feed.users
    function join() {
        const next = WeatherStore.join(locationId, units === "imperial" ? units : "metric",
            Math.max(1, Math.min(14, forecastDays)), Math.max(60000, Math.min(86400000, updateInterval)))
        if (feed) --feed.users
        feed = next
    }
    function refresh() { if (feed) feed.fetch() }
    function setLocation(place) { if (Forecast.placed(place)) WeatherStore.move(locationId, place) }
    function clearLocation() { WeatherStore.move(locationId, null) }

    property var searchResults: []
    property bool searching: false
    property string searchError: ""
    property string query: ""
    property var drop: null
    function search(text) {
        query = text.trim()
        if (drop) drop()
        drop = null
        searchError = ""
        searching = query.split(",")[0].trim().length >= 2
        if (searching) pause.restart()
        else { pause.stop(); searchResults = [] }
    }
    readonly property Timer pause: Timer {
        interval: 300
        onTriggered: {
            const comma = root.query.indexOf(",")
            const name = comma < 0 ? root.query : root.query.slice(0, comma).trim()
            const region = comma < 0 ? "" : root.query.slice(comma + 1)
            const language = Qt.locale().name.split("_")[0].toLowerCase() || "en"
            root.drop = Web.request("GET", Forecast.searchUrl(name, language), {}, undefined, 20000, (status, text) => {
                const answer = Web.json(text)
                root.drop = null
                root.searchResults = Forecast.found(answer?.results, region)
                root.searchError = status === 200 && answer ? ""
                    : status ? "Open-Meteo returned HTTP " + status + "." : "Could not connect to Open-Meteo."
                root.searching = false
            })
        }
    }
}
