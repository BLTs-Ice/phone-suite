.pragma library

// 0:07, 12:30 or 1:02:03.
function text(seconds) {
    const s = Math.max(0, Math.floor(seconds))
    const two = (n) => (n < 10 ? "0" : "") + n
    return (s >= 3600 ? Math.floor(s / 3600) + ":" + two(Math.floor(s / 60) % 60) : Math.floor(s / 60)) + ":" + two(s % 60)
}
