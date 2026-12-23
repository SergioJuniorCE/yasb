pragma Singleton
import QtQuick

// One asynchronous request at a time per call. The event loop never waits for the network.
QtObject {
    id: web
    readonly property Component deadline: Component { Timer { running: true } }

    // Calls done(status, text, xhr) once; status 0 means no answer. Returns a function that drops it.
    function request(method, url, headers, body, timeout, done) {
        const xhr = new XMLHttpRequest()
        let open = true
        const timer = deadline.createObject(web, { interval: timeout })
        function finish(status, text) {
            if (!open) return
            open = false
            timer.destroy()
            if (done) done(status, text, xhr)
        }
        timer.triggered.connect(() => { finish(0, ""); xhr.abort() })
        xhr.onreadystatechange = () => {
            if (xhr.readyState === XMLHttpRequest.DONE) finish(xhr.status, xhr.responseText)
        }
        xhr.open(method, url)
        for (const name in headers) xhr.setRequestHeader(name, headers[name])
        xhr.send(body)
        return () => {
            if (!open) return
            open = false
            timer.destroy()
            xhr.abort()
        }
    }
    function json(text) {
        try { return JSON.parse(text) } catch (e) { return null }
    }
}
