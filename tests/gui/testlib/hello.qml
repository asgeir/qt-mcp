// sonde-template
// description: A test template compiled into the tests, with a setting.
// param: greeting = "hello"  what to say
import QtQuick
import "components"
Window {
    width: 200
    height: 60
    Greeting { objectName: "greeting"; text: sonde.params.greeting }
}
