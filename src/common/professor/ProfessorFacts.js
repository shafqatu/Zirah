.pragma library
.import "help/Pages.js" as Pages

// What the professor looks up before the model answers (16 Dec 2026, "the AI
// should learn to use Zirah"): the pages of Zirah Help (src/help/pages) that
// fit the question best, in the person's own language, as short facts the
// model is told are true for this computer. Used by his card in the top bar
// (src/shell/ProfessorPanel.qml) and the Ask Professor window (src/ask), so
// both know the same. zirah-aid adds the Control Panel pages and apps the
// question is about, and AiClient how the settings are set now.

// { facts: [{from, text}], help: the page to name under the answer ("" none) }
function forQuestion(text) {
    var found = Pages.find(text, 2)
    var facts = found.map(function (p) {
        var steps = p.steps.map(function (s, i) { return (i + 1) + ". " + s.t }).join(" ")
        return { from: "Zirah Help › " + p.q, text: steps + (p.note ? " " + p.note : "") }
    })
    return { facts: facts, help: found.length && sure(text, found[0]) ? found[0].id : "" }
}

// The page is about the question, not a near miss: most of its words are the
// page's own, and no word that names the thing is missing ("turn off the
// firewall" isn't "Turn off the computer": only the everyday words match)
var everyday = ["please", "could", "would", "thanks", "thank", "computer", "zirah", "really", "right", "there", "again",
                "something", "anything", "think", "maybe", "about", "every", "where", "which", "while"]
function sure(text, p) {
    var want = Pages.meant(text)
    if (!want.length) return false
    var k = Pages.wordsOf(p), have = k.q.concat(k.w, k.k), hit = 0
    for (var i = 0; i < want.length; ++i) {
        var w = want[i]
        if (have.some(function (h) { return Pages.near(h, w) >= 0.9 })) ++hit
        else if (w.length >= 5 && everyday.indexOf(w) < 0) return false
    }
    return hit >= Math.min(2, want.length) && hit / want.length >= 0.6
}

function page(id) { return Pages.byId(id) }
