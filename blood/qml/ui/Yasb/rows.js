.pragma library
// Changes the rows of a ListModel in place, so a drag or a slider being moved is not rebuilt.
function update(model, rows, key) {
    for (let i = model.count - 1; i >= 0; --i)
        if (!rows.some(row => row[key] === model.get(i)[key])) model.remove(i)
    rows.forEach((row, at) => {
        let now = at
        while (now < model.count && model.get(now)[key] !== row[key]) ++now
        if (now === model.count) {
            model.insert(at, row)
            return
        }
        if (now !== at) model.move(now, at, 1)
        for (const name of Object.keys(row))
            if (model.get(at)[name] !== row[name]) model.setProperty(at, name, row[name])
    })
}
