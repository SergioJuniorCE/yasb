.pragma library
// Open-Meteo's answer as the model the weather widget shows. No state and no requests.

const CURRENT = {
    temperature: "temperature_2m", feelsLike: "apparent_temperature", humidity: "relative_humidity_2m",
    isDay: "is_day", precipitation: "precipitation", rain: "rain", showers: "showers", snowfall: "snowfall",
    weatherCode: "weather_code", cloudCover: "cloud_cover", pressure: "pressure_msl",
    windSpeed: "wind_speed_10m", windDirection: "wind_direction_10m", windGusts: "wind_gusts_10m"
}
const HOURLY = {
    temperature: "temperature_2m", feelsLike: "apparent_temperature", humidity: "relative_humidity_2m",
    dewPoint: "dew_point_2m", precipitationChance: "precipitation_probability", precipitation: "precipitation",
    rain: "rain", showers: "showers", snowfall: "snowfall", weatherCode: "weather_code", cloudCover: "cloud_cover",
    pressure: "pressure_msl", visibility: "visibility", windSpeed: "wind_speed_10m",
    windDirection: "wind_direction_10m", windGusts: "wind_gusts_10m", uvIndex: "uv_index", isDay: "is_day"
}
const DAILY = {
    weatherCode: "weather_code", high: "temperature_2m_max", low: "temperature_2m_min",
    feelsLikeHigh: "apparent_temperature_max", feelsLikeLow: "apparent_temperature_min",
    sunrise: "sunrise", sunset: "sunset", daylight: "daylight_duration", uvIndex: "uv_index_max",
    precipitation: "precipitation_sum", rain: "rain_sum", showers: "showers_sum", snowfall: "snowfall_sum",
    precipitationHours: "precipitation_hours", precipitationChance: "precipitation_probability_max",
    windSpeed: "wind_speed_10m_max", windGusts: "wind_gusts_10m_max", windDirection: "wind_direction_10m_dominant"
}
const CONDITIONS = {
    0: ["sunny", "Clear sky"], 1: ["cloudy", "Mainly clear"], 2: ["cloudy", "Partly cloudy"], 3: ["cloudy", "Overcast"],
    45: ["foggy", "Fog"], 48: ["foggy", "Depositing rime fog"],
    51: ["drizzle", "Light drizzle"], 53: ["drizzle", "Moderate drizzle"], 55: ["drizzle", "Dense drizzle"],
    56: ["drizzle", "Light freezing drizzle"], 57: ["drizzle", "Dense freezing drizzle"],
    61: ["rainy", "Slight rain"], 63: ["rainy", "Moderate rain"], 65: ["rainy", "Heavy rain"],
    66: ["rainy", "Light freezing rain"], 67: ["rainy", "Heavy freezing rain"],
    71: ["snowy", "Slight snow fall"], 73: ["snowy", "Moderate snow fall"], 75: ["snowy", "Heavy snow fall"], 77: ["snowy", "Snow grains"],
    80: ["rainy", "Slight rain showers"], 81: ["rainy", "Moderate rain showers"], 82: ["rainy", "Violent rain showers"],
    85: ["snowy", "Slight snow showers"], 86: ["snowy", "Heavy snow showers"],
    95: ["thunderstorm", "Thunderstorm"], 96: ["thunderstorm", "Thunderstorm with slight hail"], 99: ["thunderstorm", "Thunderstorm with heavy hail"]
}
const RAIN = [51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82]
const SNOW = [71, 73, 75, 77, 85, 86]
const PLACEHOLDERS = ["temp", "feelslike", "min_temp", "max_temp", "humidity", "pressure", "precipitation",
    "precipitation_probability", "rain_chance", "snow_chance", "wind", "wind_dir", "cloud", "uv", "location",
    "condition_text", "is_day", "sunrise", "sunset"]

function query(values) {
    return Object.keys(values).map(key => key + "=" + encodeURIComponent(values[key])).join("&")
}
function url(place, units, days) {
    const imperial = units === "imperial"
    return "https://api.open-meteo.com/v1/forecast?" + query({
        latitude: place.latitude, longitude: place.longitude,
        current: Object.values(CURRENT).join(","), hourly: Object.values(HOURLY).join(","), daily: Object.values(DAILY).join(","),
        timezone: "auto", forecast_days: days,
        temperature_unit: imperial ? "fahrenheit" : "celsius",
        wind_speed_unit: imperial ? "mph" : "kmh", precipitation_unit: imperial ? "inch" : "mm"
    })
}
function searchUrl(name, language) {
    return "https://geocoding-api.open-meteo.com/v1/search?" + query({ name, count: 100, language, format: "json" })
}

function placed(place) { return Number.isFinite(place?.latitude) && Number.isFinite(place?.longitude) }
// The saved fields of a place, and where it lies, such as "Texas, United States"
function placeRow(source) {
    const place = {}
    for (const key of ["name", "country", "admin1", "admin2", "admin3", "timezone"]) place[key] = String(source[key] || "")
    place.name = place.name || "Unknown"
    place.latitude = source.latitude
    place.longitude = source.longitude
    const parts = []
    for (const key of ["admin3", "admin2", "admin1", "country"])
        if (place[key] && place[key] !== place.name && !parts.includes(place[key])) parts.push(place[key])
    place.region = parts.join(", ")
    return place
}
function fold(text) { return String(text || "").normalize("NFKD").replace(/[\u0300-\u036f]/g, "").toLowerCase() }
function found(results, region) {
    const start = fold(region.trim())
    return (Array.isArray(results) ? results : []).filter(p => placed(p) && (!start
        || ["admin3", "admin2", "admin1", "country", "country_code"].some(key => fold(p[key]).startsWith(start))))
        .slice(0, 20).map(placeRow)
}

function condition(code, day) {
    const known = CONDITIONS[code]
    if (!known) return ["default", "Unknown"]
    if (known[0] === "sunny" && !day) return ["clearNight", known[1]]
    return [known[0] + (day ? "Day" : "Night"), known[1]]
}
function clock(moment, format) {
    const match = /T(\d\d):(\d\d)/.exec(moment || "")
    if (!match) return "--"
    if (format !== "12h") return match[1] + ":" + match[2]
    const hour = Number(match[1])
    return (hour % 12 || 12) + ":" + match[2] + (hour < 12 ? " AM" : " PM")
}
function empty(place) {
    const values = {}
    for (const key of PLACEHOLDERS) values[key] = "--"
    if (place) values.location = place.name
    return { values, condition: "default", current: {}, days: [], hours: [], upcoming: [], unitLabels: {} }
}
function complete(data) {
    return !!data?.current?.time && Array.isArray(data.hourly?.time) && data.daily?.time?.length > 0
}

function model(data, place, options) {
    const none = value => value === null || value === undefined
    const temp = value => none(value) ? "--"
        : (options.hideDecimal ? Math.floor(value + 0.5) : value) + (options.units === "imperial" ? "°F" : "°C")
    const percent = value => none(value) ? "--" : Math.floor(value + 0.5) + "%"
    const unit = {}
    for (const [part, names] of [["daily", DAILY], ["hourly", HOURLY], ["current", CURRENT]])
        for (const name in names) {
            const given = data[part + "_units"]?.[names[name]]
            if (given !== undefined) unit[name] = ({ "mp/h": "mph", "inch": "in" })[given] ?? given
        }
    const amount = (value, name) => none(value) ? "--" : value + (unit[name] ? " " + unit[name] : "")
    const take = (names, read) => {
        const row = {}
        for (const name in names) row[name] = read(names[name]) ?? null
        return row
    }
    const describe = (row, day) => { [row.condition, row.text] = condition(row.weatherCode, day) }

    const current = take(CURRENT, key => data.current[key])
    current.time = data.current.time
    current.isDay = current.isDay !== 0
    describe(current, current.isDay)
    current.temperatureText = temp(current.temperature)
    current.feelsLikeText = temp(current.feelsLike)

    const now = current.time.slice(0, 13) + ":00"
    const hours = data.hourly.time.map((time, i) => {
        const hour = take(HOURLY, key => data.hourly[key]?.[i])
        const chance = hour.precipitationChance || 0
        hour.time = time
        hour.isDay = hour.isDay !== 0
        describe(hour, hour.isDay)
        return Object.assign(hour, {
            timeText: clock(time, options.timeFormat), now: time === now,
            temperatureText: temp(hour.temperature), feelsLikeText: temp(hour.feelsLike),
            rainChance: RAIN.includes(hour.weatherCode) ? chance : 0,
            snowChance: SNOW.includes(hour.weatherCode) ? chance : 0
        })
    })
    const days = data.daily.time.slice(0, options.days).map((date, i) => {
        const day = take(DAILY, key => data.daily[key]?.[i])
        const parts = date.split("-").map(Number)
        day.date = date
        describe(day, true)
        return Object.assign(day, {
            weekday: new Date(parts[0], parts[1] - 1, parts[2], 12).getDay(),
            highText: temp(day.high), lowText: temp(day.low),
            feelsLikeHighText: temp(day.feelsLikeHigh), feelsLikeLowText: temp(day.feelsLikeLow),
            sunriseText: clock(day.sunrise, options.timeFormat), sunsetText: clock(day.sunset, options.timeFormat)
        })
    })
    const byDay = days.map(day => hours.filter(hour => hour.time.startsWith(day.date)))
    const start = hours.findIndex(hour => hour.time >= now)
    const chanceOf = key => Math.max(0, ...byDay[0].filter(h => h[key] > 0).map(h => h.precipitationChance || 0))
    const today = days[0]
    return {
        values: {
            temp: current.temperatureText, feelslike: current.feelsLikeText, min_temp: today.lowText, max_temp: today.highText,
            humidity: percent(current.humidity), pressure: amount(current.pressure, "pressure"),
            precipitation: amount(current.precipitation, "precipitation"),
            precipitation_probability: percent(today.precipitationChance),
            rain_chance: percent(chanceOf("rain")), snow_chance: percent(chanceOf("snowfall")),
            wind: amount(current.windSpeed, "windSpeed"), wind_dir: none(current.windDirection) ? "--" : current.windDirection + "°",
            cloud: percent(current.cloudCover), uv: none(today.uvIndex) ? "--" : String(today.uvIndex),
            location: place.name, condition_text: current.text, is_day: current.isDay ? "Day" : "Night",
            sunrise: today.sunriseText, sunset: today.sunsetText
        },
        condition: current.condition, current, days, hours: byDay,
        upcoming: start < 0 ? [] : hours.slice(start, start + 24), unitLabels: unit
    }
}
