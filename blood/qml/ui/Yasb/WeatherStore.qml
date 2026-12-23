pragma Singleton
import QtQuick
import "forecast.js" as Forecast

// Places are saved by Blood. Widgets that ask for the same forecast share one feed.
QtObject {
    id: store
    property var places: ({})
    property var feeds: ({})

    Component.onCompleted: {
        const saved = Blood.state.weatherPlaces ?? {}
        const kept = {}
        for (const id in saved) if (Forecast.placed(saved[id])) kept[id] = Forecast.placeRow(saved[id])
        places = kept
    }
    function move(id, place) {
        const next = Object.assign({}, places)
        if (place) next[id] = Forecast.placeRow(place)
        else delete next[id]
        places = next
        if (!Blood.state.testing) Blood.send("weather-save " + JSON.stringify(next))
    }
    function join(id, units, days, interval) {
        const key = JSON.stringify([id, units, days, interval])
        if (!feeds[key]) feeds[key] = feed.createObject(store, { locationId: id, units, days, interval })
        ++feeds[key].users
        return feeds[key]
    }

    readonly property Component feed: Component {
        QtObject {
            id: self
            required property string locationId
            required property string units
            required property int days
            required property int interval
            property int users: 0
            property var data: null
            property real fetchedAt: 0
            property bool loading: false
            property string error: ""
            property var drop: null
            readonly property var place: store.places[locationId] ?? null
            readonly property string spot: place ? place.latitude + " " + place.longitude : ""
            readonly property bool active: users > 0 && spot !== "" && !Blood.state.testing

            function reset() {
                if (drop) drop()
                drop = null
                data = null
                fetchedAt = 0
                loading = false
                error = ""
            }
            onSpotChanged: { reset(); if (active) fetch() }
            onActiveChanged: {
                if (active && Date.now() - fetchedAt >= interval) fetch()
                else if (active) timer.interval = Math.max(1, interval - (Date.now() - fetchedAt))
            }
            function fetch() {
                if (!place) return
                if (drop) drop()
                loading = true
                drop = Web.request("GET", Forecast.url(place, units, days), {}, undefined, 20000, (status, text) => {
                    const answer = Web.json(text)
                    drop = null
                    loading = false
                    if (status === 200 && Forecast.complete(answer)) {
                        error = ""
                        fetchedAt = Date.now()
                        data = answer
                    } else {
                        error = answer?.reason ? "Open-Meteo: " + answer.reason
                            : status === 200 ? "Open-Meteo sent an incomplete forecast."
                            : status ? "Open-Meteo returned HTTP " + status + "." : "Could not connect to Open-Meteo."
                    }
                    timer.interval = error ? 15000 : interval
                    timer.restart()
                })
            }
            readonly property Timer timer: Timer {
                interval: self.interval
                running: self.active && !self.loading
                onTriggered: self.fetch()
            }
        }
    }
}
