// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/diagram/diagram.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace ord;

namespace {

DiagramSize measure(std::string_view text, bool bold) {
    return {.width = static_cast<double>(text.size()) * (bold ? 9 : 8), .height = 18};
}

Diagram read(std::string_view source) {
    auto diagram = read_diagram(source, measure);
    EXPECT_TRUE(diagram) << "line " << (diagram ? 0 : diagram.error().line);
    return diagram.value_or(Diagram{});
}

const Diagram::Label* find(const Diagram& diagram, std::string_view text) {
    const auto found = std::ranges::find(diagram.labels, text, &Diagram::Label::text);
    EXPECT_NE(found, diagram.labels.end()) << text;
    return found == diagram.labels.end() ? nullptr : &*found;
}

std::size_t error_line(std::string_view source) {
    const auto diagram = read_diagram(source, measure);
    return diagram ? 9999 : diagram.error().line;
}

// No text is on another one, and all is inside.
void expect_tidy(const Diagram& diagram) {
    const auto left = [](const Diagram::Label& label) {
        const double width = measure(label.text, label.bold).width;
        return label.align == Diagram::Align::Left     ? label.at.x
               : label.align == Diagram::Align::Center ? label.at.x - (width / 2)
                                                       : label.at.x - width;
    };
    for (std::size_t i = 0; i < diagram.labels.size(); ++i) {
        const Diagram::Label& a = diagram.labels[i];
        const double a_width = measure(a.text, a.bold).width;
        EXPECT_GE(left(a), 0) << a.text;
        EXPECT_LE(left(a) + a_width, diagram.size.width) << a.text;
        EXPECT_GE(a.at.y, 9) << a.text;
        EXPECT_LE(a.at.y, diagram.size.height - 8) << a.text;
        for (std::size_t j = i + 1; j < diagram.labels.size(); ++j) {
            const Diagram::Label& b = diagram.labels[j];
            const double b_width = measure(b.text, b.bold).width;
            const bool over = left(a) < left(b) + b_width && left(b) < left(a) + a_width &&
                              std::abs(a.at.y - b.at.y) < 16;
            EXPECT_FALSE(over) << a.text << " and " << b.text;
        }
    }
    for (const Diagram::Shape& shape : diagram.shapes) {
        for (const DiagramPoint point : shape.points) {
            EXPECT_TRUE(std::isfinite(point.x) && std::isfinite(point.y));
            EXPECT_GE(point.x, 0);
            EXPECT_LE(point.x, diagram.size.width);
            EXPECT_GE(point.y, 0);
            EXPECT_LE(point.y, diagram.size.height);
        }
    }
}

} // namespace

TEST(Diagrams, AFlowGoesDown) {
    const Diagram diagram = read("graph TD\n  A[Begin] --> B{Good?}\n  B -->|yes| C(Go on)\n"
                                 "  B -- no --> D((Stop))\n  C --> D\n");
    expect_tidy(diagram);
    EXPECT_LT(find(diagram, "Begin")->at.y, find(diagram, "Good?")->at.y);
    EXPECT_LT(find(diagram, "Good?")->at.y, find(diagram, "yes")->at.y);
    EXPECT_LT(find(diagram, "yes")->at.y, find(diagram, "Go on")->at.y);
    EXPECT_LT(find(diagram, "Go on")->at.y, find(diagram, "Stop")->at.y);
}

TEST(Diagrams, DirectionsOfFlows) {
    const auto places = [](std::string_view direction) {
        const Diagram diagram = read("flowchart " + std::string(direction) + "\nA --> B");
        const DiagramPoint a = find(diagram, "A")->at;
        const DiagramPoint b = find(diagram, "B")->at;
        return std::pair(b.x - a.x, b.y - a.y);
    };
    EXPECT_GT(places("TB").second, 0);
    EXPECT_LT(places("BT").second, 0);
    EXPECT_GT(places("LR").first, 0);
    EXPECT_LT(places("RL").first, 0);
}

TEST(Diagrams, LinksOfFlows) {
    const Diagram diagram =
        read("graph LR; a & b --> c; c -.-> d; d ==> e; e --- f; f --x g; g --o h; h <--> i;\n"
             "i -. dots .-> j; j == thick ==> k; k ~~~ l; l e1@--> m; a-b --> c.d; my-node----->z");
    expect_tidy(diagram);
    find(diagram, "dots");
    find(diagram, "thick");
    find(diagram, "a-b");
    find(diagram, "c.d");
    find(diagram, "my-node");
}

TEST(Diagrams, FormsOfFlows) {
    const Diagram diagram =
        read("graph TD\na([pill]) --> b[[double]] --> c[(db)] --> d(((two)))\n"
             "e>flag] --> f{{hex}} --> g[/right/] --> h[\\left\\] --> i[/up\\] --> j[\\down/]\n"
             "k@{ shape: diam, label: \"new, one\" }\nl[\"a [text] #quot;x#quot;<br/>two\"]:::big\n"
             "classDef big fill:#f00\nstyle a fill:#fff\nclick a \"https://a.example\"\n");
    expect_tidy(diagram);
    for (const char* text : {"pill", "double", "db", "two", "flag", "hex", "right", "left", "up",
                             "down", "new, one", "a [text] \"x\""}) {
        find(diagram, text);
    }
}

TEST(Diagrams, GroupsOfFlows) {
    const Diagram diagram = read("graph TD\nsubgraph one [First part]\n  a --> b\n"
                                 "  subgraph in\n    direction LR\n    x --> y\n  end\nend\n"
                                 "subgraph two\n  c\nend\nb --> c\none --> two\na --> x\n");
    expect_tidy(diagram);
    EXPECT_LT(find(diagram, "First part")->at.y, find(diagram, "a")->at.y);
    EXPECT_NEAR(find(diagram, "x")->at.y, find(diagram, "y")->at.y, 1);
}

TEST(Diagrams, Circles) {
    expect_tidy(read("graph TD\na --> b --> c --> a\na --> a\nb --> a\n"));
}

TEST(Diagrams, SaysTheLineWithTheFault) {
    EXPECT_EQ(error_line("graph TD\n\n%% note\na --> [\n"), 4U);
    EXPECT_EQ(error_line("graph TD\nsubgraph x\na\n"), 3U);
    EXPECT_EQ(error_line("sequenceDiagram\nwhat is this\n"), 2U);
    EXPECT_EQ(error_line("pie\n\"a\" : many\n"), 2U);
    EXPECT_EQ(error_line("mindmap\n  root\n"), 0U); // not known
    EXPECT_EQ(error_line(""), 0U);
}

TEST(Diagrams, Sequences) {
    const Diagram diagram =
        read("sequenceDiagram\n  title: Tea\n  autonumber\n  participant A as Alice\n"
             "  actor B as Bob\n  A->>+B: Hello Bob, this is a long message for you\n"
             "  B-->>-A: Hi\n  Note right of B: He thinks\n  Note over A,B: both\n"
             "  loop Every day\n    A->>A: sleep\n  end\n"
             "  alt good\n    A-xB: x\n  else bad\n    B--)A: y\n  end\n"
             "  rect rgb(0,0,0)\n    A->B: z\n  end\n");
    expect_tidy(diagram);
    EXPECT_LT(find(diagram, "Alice")->at.x, find(diagram, "Bob")->at.x);
    EXPECT_LT(find(diagram, "Hi")->at.y, find(diagram, "He thinks")->at.y);
    find(diagram, "[Every day]");
    find(diagram, "[bad]");
    find(diagram, "loop");
}

TEST(Diagrams, States) {
    const Diagram diagram =
        read("stateDiagram-v2\n[*] --> Still\nStill --> Moving : push\nMoving --> [*]\n"
             "Moving : It moves\nstate \"A long name\" as s2\nstate Big {\n  [*] --> in\n"
             "  in --> [*]\n}\nMoving --> Big\nstate c <<choice>>\nStill --> c\nc --> s2\n"
             "note right of Still : A note\nnote left of s2\n  two\n  lines\nend note\n");
    expect_tidy(diagram);
    for (const char* text :
         {"Still", "It moves", "push", "A long name", "Big", "in", "A note", "two", "lines"}) {
        find(diagram, text);
    }
}

TEST(Diagrams, Classes) {
    const Diagram diagram =
        read("classDiagram\nclass Animal {\n  <<interface>>\n  +String name\n  +eat(food) bool\n}\n"
             "Animal <|-- Duck\nAnimal \"1\" *-- \"many\" Leg : has\nDuck : +swim()\n"
             "class List~T~\nDuck ..> List : uses\nfoo --o bar\nnote for Duck \"It can fly\"\n"
             "namespace N {\n  class Inner\n}\n");
    expect_tidy(diagram);
    for (const char* text : {"«interface»", "+String name", "+eat(food) bool", "has", "1", "many",
                             "List<T>", "+swim()", "It can fly", "Inner", "foo", "bar"}) {
        find(diagram, text);
    }
    EXPECT_LT(find(diagram, "Animal")->at.y, find(diagram, "Duck")->at.y);
}

TEST(Diagrams, Entities) {
    const Diagram diagram =
        read("erDiagram\nCUSTOMER ||--o{ ORDER : places\nORDER ||--|{ LINE-ITEM : contains\n"
             "CUSTOMER {\n  string name PK \"the name\"\n  int age\n}\np[Person] }|..|| CUSTOMER : "
             "is\n");
    expect_tidy(diagram);
    find(diagram, "string name PK \"the name\"");
    find(diagram, "LINE-ITEM");
    find(diagram, "Person");
}

TEST(Diagrams, Pies) {
    const Diagram diagram =
        read("pie showData title Pets\n  \"Dogs\" : 75\n  \"Cats: all\" : 25\n  \"Rats\" : 0\n");
    expect_tidy(diagram);
    find(diagram, "75%");
    find(diagram, "Cats: all [25]");
    find(diagram, "Pets");
}

TEST(Diagrams, GanttCharts) {
    const Diagram diagram =
        read("gantt\n  title Plan\n  dateFormat YYYY-MM-DD\n  excludes weekends\n  section One\n"
             "  First :done, a1, 2026-01-05, 5d\n  Second :crit, after a1, 3d\n  section Two\n"
             "  Third :active, b, 2026-01-08, 2026-01-20\n  End :milestone, 2026-01-20, 0d\n");
    expect_tidy(diagram);
    find(diagram, "2026-01-07");
    find(diagram, "Second");
    find(diagram, "Two");
}

TEST(Diagrams, LargeOnesAreFastOrRefused) {
    std::string chain = "graph TD\n";
    for (int i = 0; i < 500; ++i) {
        chain += "n" + std::to_string(i) + " --> n" + std::to_string(i + 1) + "\nn0 --> n" +
                 std::to_string(i + 1) + "\n";
    }
    read(chain);
    chain += chain.substr(9);
    chain += chain.substr(9);
    EXPECT_NE(error_line(chain), 0U);
    std::string deep = "graph TD\n";
    for (int i = 0; i < 100; ++i) {
        deep += "subgraph s" + std::to_string(i) + "\n";
    }
    EXPECT_EQ(error_line(deep), 33U);
}
