/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Files;

export namespace luna::native
{
    auto Say(Workspace& w, const char* text) noexcept -> void
    {
        Print(w, text, Length(text));
    }

    auto Decimal(Workspace& w, Word number) noexcept -> void
    {
        char digits[24];
        Id i = 24;
        do
        {
            --i;
            digits[i] = static_cast<char>('0' + number % 10);
            number /= 10;
        }
        while (number);
        Print(w, digits + i, 24 - i);
    }

    auto Report(Workspace& w) noexcept -> void
    {
        if (!w.Status) return;
        const auto& file = w.Files[w.ErrorModule];
        if (file.Length) Print(w, file.Path, file.Length);
        else Say(w, "<stdin>");
        auto point = w.Stream[w.LineToken].Begin;
        if (point >= file.Start && point < file.End)
        {
            Id line = 1;
            Id first = file.Start;
            for (Id i = first; i < point; ++i)
            {
                if (w.Source[i] == '\n')
                {
                    ++line;
                    first = i + 1;
                }
            }
            Say(w, ":");
            Decimal(w, line);
            Say(w, ":");
            Decimal(w, point - first + 1);
            Say(w, " ");
            Id last = first;
            while (last < file.End && w.Source[last] != '\n' && last - first < 220) ++last;
            Print(w, w.Source + first, last - first);
        }
        Say(w, "\n");
        Say(w, w.Message);
        if (w.DetailLength)
        {
            Say(w, " (");
            Print(w, w.Detail, w.DetailLength);
            Say(w, ")");
        }
        if (w.Expected)
        {
            Say(w, " expected token ");
            Decimal(w, w.Expected);
        }
        if (w.Current)
        {
            Id symbol = w.Routines[w.Current].SymbolId;
            Id name = w.Names[symbol].Name;
            Say(w, " while emitting ");
            if (name < TokenLimit) Print(w, w.Source + w.Stream[name].Begin, w.Stream[name].Length);
            else Decimal(w, name);
            Say(w, " function ");
            Decimal(w, w.Compiled);
        }
        Say(w, "\n");
    }
}
