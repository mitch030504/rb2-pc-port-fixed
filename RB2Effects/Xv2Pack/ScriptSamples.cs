/// <summary>Good and damaged script.json texts used to compare with RB2Effects.dll.</summary>
static class ScriptSamples
{
    public static IEnumerable<(string Name, string Json)> All()
    {
        yield return ("small", Root());
        yield return ("full", """
            {"skill":"Kamé","id2":7,"entry":3,"followTarget":false,"timeScale":1.5,"skillEepk":"a.eepk","charaEepk":5,"skillBsa":null,"commonBsa":"c.bsa","extra":[1],
             "anchors":[{"bit":1,"frame":20},{"frame":-4,"bit":2}],"eepks":["x.eepk",null,"y.eepk"],"notes":["one",null,"two"],"commonEepks":{"3":"three"," -4 ":"four","3":"again","9":null},
             "skeleton":[["root",-1],["b_Head",0,"more"],[null,1]],
             "items":[{"kind":"effect","bit":1,"delay":2},
              {"kind":"bac","bit":-1,"delay":0,"frame":4,"index":5,"eepk":"e","effect":600,"bone":"b_Head","fromBone":"b_R_Hand","off":true,"bac":"AQID/w==","start":7,"duration":8,"flags":9,"param":0.25,"note":"n",
               "position":[1,2.5,-3],"move":[4,5,6,7],"turn":[1e2,1e-3,0],"size":2.5,"speed":0.5,"skip":3,"stop":4},
              {"kind":null,"bit":0,"delay":0,"eepk":null,"bone":null,"fromBone":3,"note":null,"off":false,"size":0,"speed":-1,"skip":-3,"stop":-4,"bac":" A Q == "},
              {"kind":"x","kind":"last","bit":1,"delay":1,"size":1e50}]}
            """);
        // Each of these changes one thing. Some are fine, most are refused.
        (string Name, string Json)[] roots = [("skillnull", "\"skill\":null"), ("skillnumber", "\"skill\":1"), ("follownull", "\"followTarget\":null"), ("scalezero", "\"timeScale\":0"), ("scaletext", "\"timeScale\":\"1\""),
            ("entryfloat", "\"entry\":1.5"), ("entrywhole", "\"entry\":1.0"), ("entrybig", "\"entry\":3000000000"), ("eepksobject", "\"eepks\":{}"), ("eepksnumber", "\"eepks\":[1]"), ("commonname", "\"commonEepks\":{\"x\":\"y\"}"), ("commonarray", "\"commonEepks\":[]"),
            ("bone", "\"skeleton\":[[\"a\"]]"), ("bonetext", "\"skeleton\":[\"a\"]"), ("anchor", "\"anchors\":[{\"bit\":1}]"), ("id2text", "\"id2\":\"1\""), ("comma", "\"entry\":1,"), ("comment", "/* no */ \"entry\":1")];
        foreach (var (name, json) in roots) yield return ("root_" + name, Root(json));
        (string Name, string Json)[] items = [("nothing", ""), ("offtext", "\"off\":\"x\""), ("bacnull", "\"bac\":null"), ("bacbad", "\"bac\":\"A\""), ("position", "\"position\":[1,2]"), ("positionnull", "\"position\":null"),
            ("param", "\"param\":null"), ("sizenull", "\"size\":null"), ("frame", "\"frame\":null"), ("bitagain", "\"bit\":5"), ("bittext", "\"bit\":\"5\"")];
        foreach (var (name, json) in items) yield return ("item_" + name, Root("\"items\":[{\"kind\":\"k\",\"bit\":1,\"delay\":2" + (json == "" ? "" : "," + json) + "}]"));
        yield return ("item_nodelay", Root("\"items\":[{\"kind\":\"k\",\"bit\":1}]"));
        yield return ("noitems", """{"id2":0,"anchors":[]}""");
        yield return ("array", "[]");
        yield return ("empty", "");
        yield return ("mark", "\ufeff" + Root());
        yield return ("tail", Root() + " x");
    }

    /// <summary>A script that starts and ends effects without parts at many different times.</summary>
    public static string Run(int seed)
    {
        var random = new Random(seed);
        string[] files = ["fx/none.eepk", "fx/none.eepk", "fx/none.eepk", "FX/None.eepk", "fx/bad.eepk", "fx/missing.eepk"], speeds = ["0.1", "0.25", "0.03", "1", "3", "0.7", "0"];
        var items = Enumerable.Range(0, 30).Select(i => $$"""
            {"kind":"{{(i == 7 ? "other" : "effect")}}","bit":{{random.Next(4)}},"delay":{{random.Next(-3, 40)}},"effect":{{(random.Next(8) == 0 ? 42 : 1)}},"speed":{{speeds[random.Next(speeds.Length)]}},
             "skip":{{(random.Next(3) == 0 ? random.Next(12) : 0)}},"stop":{{(random.Next(3) == 0 ? random.Next(20) : 0)}},"off":{{(random.Next(9) == 0 ? "true" : "false")}}{{(i == 8 ? "" : $",\"eepk\":\"{files[random.Next(files.Length)]}\"")}}}
            """);
        return $$"""{"id2":{{seed}},"anchors":[],"timeScale":{{(seed % 3 == 0 ? "1" : "0.8")}},"items":[{{string.Join(",", items)}}]}""";
    }

    static string Root(string more = "") => "{\"id2\":1,\"anchors\":[],\"items\":[]" + (more == "" ? "" : "," + more) + "}";
}
