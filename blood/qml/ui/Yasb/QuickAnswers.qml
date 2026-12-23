pragma Singleton
import QtQuick

// Questions to Windows and their answers, and what Quick Launch keeps, the same for every bar.
QtObject {
    id: root
    property int asked: 0
    property var waiting: ({})
    property var kept: ({})
    readonly property var answers: Blood.state.quickAnswers ?? null
    readonly property var saved: Blood.state.quickKept ?? null

    // Lists from Blood are not JavaScript arrays
    onSavedChanged: kept = JSON.parse(JSON.stringify(saved ?? {}))
    onAnswersChanged: {
        for (const answer of Array.from(answers?.items ?? [])) {
            const done = waiting[answer.id]
            delete waiting[answer.id]
            if (done) done(Array.from(answer.rows, row => Array.from(row)))
        }
    }
    // Calls done(rows) once, unless another search for files comes first
    function ask(what, args, done) {
        const id = ++asked
        if (done) waiting[id] = done
        Blood.send("quick-ask " + id + " " + what + " " + args.map(arg => String(arg).replace(/\u001f/g, "")).join("\u001f"))
        return id
    }
    function keep(name, value) {
        kept[name] = value
        Blood.send("quick-save " + name + " " + JSON.stringify(value))
    }
}
