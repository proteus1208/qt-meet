import QtQuick

Item {
    id: root
    property string name
    property color color: "white"
    property int size: 20
    implicitWidth: size
    implicitHeight: size
    readonly property string outline: ({
        home: "M3 10L12 3L21 10V20H15V13H9V20H3Z",
        key: "M14 14A6 6 0 1 0 10 10L2 18V22H6V19H9V17H11ZM17 7h.01",
        tag: "M3 3H12L21 12L12 21L3 12ZM8 8H8.01",
        crown: "M2 6L7 11L12 4L17 11L22 6L19 17H5ZM6 20H18",
        up: "M12 20V4M5 11L12 4L19 11",
        down: "M12 4V20M5 13L12 20L19 13",
        minimize: "M4 12H20",
        maximize: "M5 5H19V19H5Z",
        restore: "M8 8H4V20H16V8H8M8 5V4H20V16H19",
        edit: "M4 16L16 4Q18 2 20 4Q22 6 20 8L8 20L3 21ZM14 6L18 10",
        trash: "M3 6H21M9 6V3H15V6M5 6L6 21H18L19 6M10 10V17M14 10V17",
        more: "M5 12h.2M12 12h.2M19 12h.2",
        block: "M22 12A10 10 0 1 1 2 12A10 10 0 0 1 22 12M5 5L19 19",
        reply: "M10 4L2 11L10 18V14Q17 14 22 20Q21 9 10 8Z",
        calendar: "M5 5H19Q21 5 21 7V19Q21 21 19 21H5Q3 21 3 19V7Q3 5 5 5ZM7 3V7M17 3V7M3 10H21M8 14H9M12 14H13M16 14H17M8 17H9M12 17H13",
        clock: "M22 12A10 10 0 1 1 2 12A10 10 0 1 1 22 12M12 6V12L16 14",
        hand: "M7 12V5A1.5 1.5 0 0 1 10 5V11V3A1.5 1.5 0 0 1 13 3V11V4A1.5 1.5 0 0 1 16 4V11V7A1.5 1.5 0 0 1 19 7V15A7 7 0 0 1 6 19L2 13Q1 10 4 10L7 13",
        heart: "M12 21L4 13C-3 6 7 -1 12 6C17 -1 27 6 20 13Z",
        leaf: "M5 18Q-1 6 13 5Q19 5 21 2Q23 24 5 18M3 21L15 10",
        cup: "M3 9H17V16Q17 21 12 21H8Q3 21 3 16ZM17 10H19A3 3 0 1 1 19 16H17M6 3V5M10 2V5M14 3V5",
        plane: "M3 8L14 10L20 4Q23 1 22 6L16 12L17 22L14 20L12 14L7 18L7 21L3 17L6 17L10 12L3 8Z",
        emoji: "M22 12A10 10 0 1 1 2 12A10 10 0 1 1 22 12M8 14Q12 20 16 14M8.5 9V9.6M15.5 9V9.6",
        dropup: "M6 15L12 9L18 15",
        chevron: "M6 9L12 15L18 9",
        panel: "M3 5Q3 3 5 3H19Q21 3 21 5V19Q21 21 19 21H5Q3 21 3 19ZM14 3V21",
        star: "M12 2L15 8.5L22 9L16.8 14L18.2 21.5L12 18L5.8 21.5L7.2 14L2 9L9 8.5Z",
        grip: "M5 7H19M5 12H19M5 17H19",
        pin: "M8 3H16L15 5V11L19 15H5L9 11V5ZM12 15V22",
        expand: "M3 9V3H9M15 3H21V9M3 15V21H9M15 21H21V15",
        collapse: "M3 9H9V3M15 3V9H21M3 15H9V21M15 21V15H21",
        image: "M3 4H21V20H3ZM3 17L9 11L14 16L17 13L21 17M16 8A1 1 0 1 0 18 8A1 1 0 1 0 16 8",
        music: "M9 18V5L20 3V16M9 9L20 7M9 18A3.5 3 0 1 1 2 18A3.5 3 0 1 1 9 18M20 16A3.5 3 0 1 1 13 16A3.5 3 0 1 1 20 16",
        record: "M22 12A10 10 0 1 1 2 12A10 10 0 1 1 22 12M16 12A4 4 0 1 1 8 12A4 4 0 1 1 16 12M14 12A2 2 0 1 1 10 12A2 2 0 1 1 14 12M12 11V13",
        hangup: "M2 15Q2 9 12 9Q22 9 22 15V17H17L16 13Q12 12 8 13L7 17H2Z",
        micOff: "M3 3L21 21M9 4A3 3 0 0 1 15 5V10M9 10V12A3 3 0 0 0 13 15M5 10V11A7 7 0 0 0 16 17M19 10V12L18 14M12 18V22M8 22H16",
        videoOff: "M2 2L22 22M8 5H15Q17 5 17 7V12L22 8V17M4 5Q2 5 2 7V17Q2 19 4 19H15Q17 19 17 17",
        muted: "M3 9H7L13 4V20L7 15H3ZM17 10L22 15M22 10L17 15",
        signal: "M3 19V16M9 19V12M15 19V8M21 19V4",
        chat: "M20 15Q20 18 17 18H9L4 22V18Q2 17 2 15V6Q2 3 5 3H17Q20 3 20 6ZM7 9H15M7 13H12",
        people: "M13 8A4 4 0 1 1 5 8A4 4 0 1 1 13 8M2 21V19Q2 15 9 15T16 19V21M16 4Q22 8 16 12M18 15Q22 16 22 20",
        video: "M2 7Q2 5 4 5H14Q16 5 16 7V17Q16 19 14 19H4Q2 19 2 17ZM16 10L22 6V18L16 14",
        folder: "M2 6Q2 4 4 4H9L12 7H20Q22 7 22 9V18Q22 20 20 20H4Q2 20 2 18Z",
        announce: "M3 9H9L20 4V20L9 15H3ZM9 9V15M5 15L7 21H10L8 15",
        activity: "M2 12H7L10 4L14 20L17 12H22",
        bolt: "M14 2L4 14H11L10 22L20 10H13Z",
        mini: "M3 4H21V20H3ZM12 11H18V17H12Z",
        live: "M14 12A2 2 0 1 1 10 12A2 2 0 1 1 14 12M7.8 7.8Q3.8 12 7.8 16.2M16.2 7.8Q20.2 12 16.2 16.2M5 5Q-1 12 5 19M19 5Q25 12 19 19",
        transfer: "M6 3V20M2 7L6 3L10 7M18 4V21M14 17L18 21L22 17",
        exit: "M10 4H5Q3 4 3 6V18Q3 20 5 20H10M10 12H22M17 7L22 12L17 17",
        settings: "M3 6H7M11 6H21M3 18H13M17 18H21M11 6A2 2 0 1 1 7 6A2 2 0 1 1 11 6M17 18A2 2 0 1 1 13 18A2 2 0 1 1 17 18",
        storage: "M3 6C3 1 21 1 21 6V18C21 23 3 23 3 18ZM3 6C3 11 21 11 21 6M3 12C3 17 21 17 21 12",
        server: "M3 4H21V10H3ZM3 14H21V20H3ZM7 7H8M7 17H8",
        user: "M16 7A4 4 0 1 1 8 7A4 4 0 1 1 16 7M4 21V19Q4 15 12 15T20 19V21",
        lock: "M5 10H19V21H5ZM8 10V7A4 4 0 0 1 16 7V10M12 15V17",
        eye: "M2 12Q12 -2 22 12Q12 26 2 12ZM15 12A3 3 0 1 1 9 12A3 3 0 1 1 15 12",
        arrow: "M4 12H20M14 6L20 12L14 18",
        back: "M20 12H4M10 6L4 12L10 18",
        plus: "M5 12H19M12 5V19",
        power: "M12 3V12M7 5.8A9 9 0 1 0 17 5.8",
        coin: "M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12M15 9A4 4 0 1 0 15 15",
        close: "M6 6L18 18M6 18L18 6",
        search: "M18 10.5A7.5 7.5 0 1 1 3 10.5A7.5 7.5 0 1 1 18 10.5M16 16L21 21",
        phone: "M4 3H8L10 8L7 10Q9 15 14 17L16 14L21 16V20Q21 22 17 21Q5 18 3 7Q2 3 4 3Z",
        send: "M4 12H20M12 4L20 12L12 20",
        receipt: "M1.8 13L5.5 16.7L16 6.2M10 15.5L11.3 16.8L22.1 6",
        sent: "M4 13L8 17L19 6",
        warning: "M22 12A10 10 0 1 1 2 12A10 10 0 1 1 22 12M12 6V13M12 17V17.2",
        next: "M9 5L16 12L9 19",
        zoomIn: "M18 10A8 8 0 1 1 2 10A8 8 0 0 1 18 10M16 16L22 22M6 10H14M10 6V14",
        zoomOut: "M18 10A8 8 0 1 1 2 10A8 8 0 0 1 18 10M16 16L22 22M6 10H14",
        gift: "M3 8H21V12H3Z M5 12V21H19V12 M12 8V21 M12 8Q3 8 6 3Q9 1 12 8Q15 1 18 3Q21 8 12 8",
        clip: "M20 11L11 20A5.7 5.7 0 0 1 3 12L13 2A4 4 0 0 1 19 8L9 18A2.1 2.1 0 0 1 6 15L15 6",
        download: "M12 3V16M7 11L12 16L17 11M3 16V20H21V16",
        refresh: "M20 10A8.2 8.2 0 1 0 19 17M20 4V10H14",
        file: "M5 2H14L20 8V22H5ZM14 2V8H20M9 13H16M9 17H14",
        play: "M6 3L21 12L6 21Z",
        pause: "M8 5V19M16 5V19",
        stop: "M5 5H19V19H5Z",
        mic: "M9 5A3 3 0 0 1 15 5V11A3 3 0 0 1 9 11ZM5 10V11A7 7 0 0 0 19 11V10M12 18V22",
        speaker: "M3 9H7L13 4V20L7 15H3ZM16 9Q19 12 16 15M19 6Q25 12 19 18",
        displays: "M2 4H14V14H2ZM5 18H10M8 14V18M14 9H22V18H12V14M17 18V21M14 21H20",
        screen: "M3 4H21V17H3ZM8 21H16M12 17V21M12 14V7M9 10L12 7L15 10",
        undo: "M9 5L3 11L9 17M3 11H15Q21 11 21 18",
        redo: "M15 5L21 11L15 17M21 11H9Q3 11 3 18",
        cut: "M10 7A3.5 3.5 0 1 1 3 7A3.5 3.5 0 1 1 10 7M10 17A3.5 3.5 0 1 1 3 17A3.5 3.5 0 1 1 10 17M9 9L21 20M9 15L21 4",
        paste: "M8 5H4V21H20V5H16M8 3H16V8H8ZM8 13H16M8 17H13",
        copy: "M9 9H21V21H9ZM5 16H3V3H16V5",
        check: "M4 12L9 17L20 6"
    })[root.name] || ""
    // The software backend samples scaled images differently. Render at native pixels there.
    Image {
        anchors.fill: parent
        readonly property int pixels:Math.ceil(root.size*(GraphicsInfo.api===GraphicsInfo.Software ? Screen.devicePixelRatio : 3))
        sourceSize:Qt.size(pixels,pixels)
        smooth: true
        mipmap: true
        source: !root.outline ? "" : "data:image/svg+xml," + encodeURIComponent(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'>" +
            "<path d='" + root.outline + "' fill='none' stroke='" + ("#"+String(root.color).slice(-6)) +
            "' stroke-width='" + (root.name === "send" ? 2.6 : root.name === "more" ? 3 : 1.85) +
            "' stroke-linecap='round' stroke-linejoin='round'/></svg>")
    }
}
