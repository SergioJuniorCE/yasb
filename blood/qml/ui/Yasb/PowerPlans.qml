pragma Singleton
import QtQuick

QtObject {
    readonly property var plans: Blood.state.plans?.items ?? []
    readonly property string activeId: Blood.state.plans?.active ?? ""
    readonly property string error: Blood.state.plans?.error ?? ""
    readonly property bool loading: !Blood.state.plans
    function refresh() { Blood.send("plans-refresh") }
    function selectPlan(id) {
        if (id !== activeId && plans.some(plan => plan.id === id))
            Blood.send("plan " + id)
    }
}
