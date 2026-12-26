import QtQuick
import QtMeet.Server
import "components"

Avatar {
    id: portrait
    property var person
    name: person?.name || ""
    seed: Number(person?.id || 0)
    premiumFrame: !!person?.frame
    readonly property string key: visible && seed && person?.avatarRevision ? seed+"/"+person.avatarRevision : ""
    onKeyChanged: {
        loadPortrait(null)
        if (key) Admin.portrait(seed,person.avatarRevision)
    }
    Connections {
        target: Admin
        function onPortraitReady(user,revision,url) {
            if (portrait.key===user+"/"+revision) portrait.loadPortrait(url)
        }
    }
}
