import QtQuick
import QtQuick.Controls
import QtMeet

// Keep sinks attached to stable items during every transition. Reflow changes
// only geometry, never the stream identity, capture source or decoder.
Rectangle {
    id: stage
    required property var sessionCall
    property bool direct: false
    property bool compact: false
    readonly property var host: Window.window
    readonly property int participants: people.count
    readonly property var presenters: sessionCall.participants.presenters || []
    readonly property int shares: presenters.length
    readonly property int gap: compact ? 2 : 10
    readonly property bool side: width > height*1.22 && width >= 620
    readonly property real strip: side ? Math.min(width*0.3,Math.max(172,width*0.23)) :
                                        Math.min(height*0.34,Math.max(108,height*0.26))
    property string focusKey: ""
    readonly property bool focused: !!focusKey
    color: "#14171c"
    clip: true

    // Animate changes of participants, not window or divider geometry.
    property bool reflow: false
    function beginReflow() { reflow=true; settle.restart() }
    onParticipantsChanged: beginReflow()
    onPresentersChanged: beginReflow()
    onFocusKeyChanged: beginReflow()
    onWidthChanged: reflow=false
    onHeightChanged: reflow=false
    Timer { id:settle; interval:270; onTriggered:stage.reflow=false }
    Shortcut { sequence:"Escape"; enabled:stage.visible && stage.focused; onActivated:stage.focusKey="" }
    Item { objectName:"meetingSpotlight"; visible:stage.focused }
    function gridRect(n,i,x,y,w,h) {
        n=Math.max(1,n)
        let columns=1, area=-1
        // Maximize the visible 16:9 picture, keeping the last row centered.
        for (let c=1;c<=n;++c) {
            const fit=Math.min((w+gap)/c-gap,((h+gap)/Math.ceil(n/c)-gap)*16/9)
            if (fit>area) { columns=c; area=fit }
        }
        const rows=Math.ceil(n/columns), row=Math.floor(i/columns)
        const colsHere=Math.min(columns,n-row*columns)
        const dx=(w+gap)/columns, dy=(h+gap)/rows
        return Qt.rect(Math.round(x+((columns-colsHere)/2+i%columns)*dx),Math.round(y+row*dy),
                       Math.max(1,Math.floor(dx)-gap),Math.max(1,Math.floor(dy)-gap))
    }
    function placement(i,local,presentation,aspect) {
        const w=width,h=height
        if (shares) {
            if (presentation)
                return gridRect(shares,i,0,0,side ? w-strip-gap : w,side ? h : h-strip-gap)
            return gridRect(participants,i,side ? w-strip : 0,side ? 0 : h-strip,side ? strip : w,side ? h : strip)
        }
        if (!direct) return gridRect(participants,i,0,0,w,h)
        if (!local) return Qt.rect(0,0,w,h)
        const pw=Math.min(240,w*0.29), ph=Math.min(h*0.36,pw/Math.max(0.2,aspect))
        return Qt.rect(w-pw-gap,h-ph-gap,pw,ph)
    }
    component Glide: NumberAnimation { duration:260; easing.type:Easing.OutCubic }
    component Card: VideoTile {
        id: card
        required property int slot
        property bool ready:false
        readonly property bool spotlight: stage.focused && stage.focusKey===objectName
        readonly property rect dest: spotlight ? Qt.rect(0,0,stage.width,stage.height) :
            stage.placement(slot,isLocal,screenShare,contentAspect)
        x: dest.x; y: dest.y
        width: dest.width; height: dest.height
        opacity: !ready || (stage.focused && !spotlight) ? 0 : 1
        scale: ready ? 1 : 0.95
        enabled: !stage.focused || spotlight
        Behavior on x { enabled:card.ready && stage.reflow; Glide {} }
        Behavior on y { enabled:card.ready && stage.reflow; Glide {} }
        Behavior on width { enabled:card.ready && stage.reflow; Glide {} }
        Behavior on height { enabled:card.ready && stage.reflow; Glide {} }
        Behavior on opacity { NumberAnimation { duration:150 } }
        Behavior on scale { Glide {} }
        onVisibleChanged: if (!visible && spotlight) stage.focusKey=""
        TapHandler {
            onDoubleTapped: {
                stage.focusKey=card.spotlight ? "" : card.objectName
            }
        }
        Component.onCompleted: {
            if (screenShare) stage.sessionCall.attachPresentation(seed,videoSink)
            else if (isLocal) stage.sessionCall.attachLocalPreview(videoSink)
            else stage.sessionCall.attachVideoSink(seed,videoSink)
            ready=true
        }
        // The engine uses QPointer for all sinks. Do not detach a newer item
        // for the same user while an old view is being destroyed.
        Component.onDestruction: if (stage && stage.focusKey===objectName) stage.focusKey=""
    }
    Repeater {
        id:people
        model:stage.visible ? stage.sessionCall.participants : null
        delegate: Item {
            id:person
            required property var model
            required property int index
            readonly property int position: stage.presenters.indexOf(model.userId)
            anchors.fill:parent
            z: camera.spotlight || (presentation.item?.inFocus ?? false) ? 5 : model.isLocal ? 2 : 1
            Card {
                id:camera
                objectName: stage.direct ? (isLocal ? "localVideo" : "remoteVideo") : "meetingTile-"+seed
                slot:person.index
                displayName:person.model.displayName
                seed:person.model.userId
                isLocal:person.model.isLocal
                primary:stage.direct && !stage.shares && !isLocal
                audioOn:isLocal ? stage.sessionCall.micEnabled : person.model.audioOn
                videoOn:isLocal ? stage.sessionCall.cameraEnabled : person.model.videoOn
                voiceLevel:person.model.voiceLevel
                visible:!stage.direct || !isLocal || videoOn || stage.shares>0
            }
            Loader {
                id:presentation
                active:person.position>=0
                anchors.fill:parent
                sourceComponent: Item {
                    readonly property bool inFocus:share.spotlight
                    Card {
                        id:share
                        slot:Math.max(0,person.position)
                        objectName:"presentation-"+seed
                        seed:person.model.userId
                        displayName:isLocal ? qsTr("Your screen") : qsTr("%1’s screen").arg(person.model.displayName)
                        isLocal:person.model.isLocal
                        videoOn:true
                        screenShare:true
                    }
                }
            }
        }
    }
}
