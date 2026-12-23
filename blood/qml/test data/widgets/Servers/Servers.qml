import Yasb.Widgets

ServerMonitor {
    settings.servers: ["example.com", { name: "Router", url: "http://192.168.1.1" }]
    settings.updateInterval: 60
}
