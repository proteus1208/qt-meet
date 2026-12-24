import QtQuick

Rectangle {
    id: coin
    property int size: 19
    implicitWidth: size
    implicitHeight: size
    radius: size/2
    border.width: 1
    border.color: "#cd8218"
    gradient: Gradient {
        GradientStop { position: 0; color: "#ffed93" }
        GradientStop { position: 1; color: "#ffa624" }
    }
    Rectangle {
        anchors.centerIn: parent
        width: coin.size * 0.73; height: width; radius: width / 2
        color: "#ffbe35"; border.color: "#df8d18"
        Rectangle {
            anchors.centerIn: parent; width: coin.size*0.32; height: width
            rotation: 45; radius: width*0.2; color: "#fff2b9"
        }
    }
    Accessible.name: qsTr("Credits")
}
