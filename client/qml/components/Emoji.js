.pragma library

// Keep each Unicode sequence intact, including variation selectors and joiners.
const groups = [
    [
        "😀 grin happy", "😃 smile happy", "😄 laugh", "😁 beam happy", "😆 laugh", "😅 sweat smile", "😂 joy tears laugh",
        "🤣 rolling laugh", "😊 blush smile", "🙂 smile", "🙃 upside down", "😉 wink", "😇 angel", "😍 heart eyes love",
        "🥰 love hearts", "😘 kiss", "😋 yum", "😜 wink tongue", "🤪 silly", "🤗 hug", "🤩 star eyes",
        "🥳 party celebrate", "😎 cool sunglasses", "🤓 nerd", "🤔 thinking", "🤫 quiet shush", "🤭 giggle", "🫡 salute",
        "😏 smirk", "😐 neutral", "🙄 roll eyes", "😬 grimace", "😳 blush shocked", "😮 wow", "🤯 mind blown",
        "😴 sleep", "🥱 yawn", "😌 relieved", "😔 sad", "😢 cry sad", "😭 sob tears", "🥺 please",
        "😞 disappointed", "😟 worried", "😨 scared", "😱 scream", "🤦 facepalm", "😤 frustrated", "😡 angry",
        "🤒 sick fever", "😷 mask", "🤧 sneeze", "🥶 cold", "🥵 hot", "🤖 robot", "👻 ghost"
    ],
    [
        "👋 wave hello bye", "👍 thumbs up yes like", "👎 thumbs down no dislike", "👏 clap applause", "🙌 hooray", "🤝 handshake deal", "🙏 thanks pray",
        "👌 ok", "✌️ peace victory", "🤞 fingers crossed luck", "🤟 love you", "🤘 rock", "🤙 call me", "✋ raised hand stop",
        "✊ fist", "👊 fist bump", "💪 strong muscle", "✍️ write", "🫶 heart hands", "🤲 palms", "🤷 shrug",
        "👈 left", "👉 right", "👆 up", "👇 down", "☝️ point", "👀 eyes look", "🙋 raise hand"
    ],
    [
        "❤️ red heart love", "🧡 orange heart", "💛 yellow heart", "💚 green heart", "💙 blue heart", "💜 purple heart", "🖤 black heart",
        "🤍 white heart", "🤎 brown heart", "💔 broken heart", "❤️‍🔥 heart on fire", "💕 two hearts", "💖 sparkling heart", "💯 hundred",
        "✅ check done yes", "❌ cross no", "❗ exclamation", "❓ question", "⚠️ warning", "⭐ star", "✨ sparkles",
        "🔥 fire", "🎉 party celebration", "🎊 confetti", "💡 idea light", "💬 chat", "🔔 bell", "⏰ alarm clock"
    ],
    [
        "🐶 dog", "🐱 cat", "🐭 mouse", "🐰 rabbit", "🦊 fox", "🐻 bear", "🐼 panda",
        "🐨 koala", "🐯 tiger", "🦁 lion", "🐵 monkey", "🙈 see no evil", "🐥 chick", "🐧 penguin",
        "🐸 frog", "🐢 turtle", "🐝 bee", "🦋 butterfly", "🌱 sprout", "🍀 clover luck", "🌷 tulip",
        "🌹 rose", "🌻 sunflower", "🌴 palm", "☀️ sun", "🌙 moon", "🌈 rainbow", "🌊 wave"
    ],
    [
        "☕ coffee tea", "🍵 green tea", "🥤 drink", "🍺 beer", "🥂 cheers", "💧 water", "🍎 apple",
        "🍊 orange", "🍋 lemon", "🍌 banana", "🍉 melon", "🍇 grapes", "🍓 strawberry", "🍒 cherries",
        "🍕 pizza", "🍔 burger", "🍟 fries", "🌮 taco", "🍜 noodles", "🍣 sushi", "🥗 salad",
        "🥐 croissant", "🍦 ice cream", "🍩 donut", "🍪 cookie", "🎂 birthday cake", "🍫 chocolate", "🍿 popcorn"
    ],
    [
        "🚀 rocket launch", "✈️ plane travel", "🚗 car", "🚲 bike", "🚆 train", "🏠 home", "🌍 world earth",
        "🎯 target", "🏆 trophy win", "🥇 gold medal", "⚽ football soccer", "🏀 basketball", "🎮 game", "🎁 gift",
        "🎵 music", "🎧 headphones", "🎤 microphone", "🎬 movie", "📷 camera", "📞 phone call", "💻 laptop computer",
        "📅 calendar meeting", "📌 pin", "📝 note", "📎 attachment", "🔗 link", "📢 announcement", "🔒 lock"
    ]
]

const entries = [].concat(...groups)
const symbols = new Set(entries.map(entry => entry.split(" ")[0]))

function search(query) {
    const words = query.toLowerCase().split(/\s+/)
    return entries.filter(entry => words.every(word => entry.includes(word)))
}
