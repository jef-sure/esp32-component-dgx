const tick 1
enum mood calm {wary 3} alert
proc guard {} { return [list $tick [lamp HIGH -mood alert]] }
