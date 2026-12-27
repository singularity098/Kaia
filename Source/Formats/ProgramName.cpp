#include "ProgramName.h"
#include "Parsers.h"
#include "SampleSource.h"
#include <string>
#include <string_view>

namespace kaia
{

namespace
{
    constexpr const char* kDataFolder = "_[ProgramData]";

    std::string utf8 (const juce::String& s)   { return s.toStdString(); }

    std::string xmlEscaped (const juce::String& s, bool asciiOnly)
    {
        juce::String r;
        for (auto p = s.getCharPointer(); ! p.isEmpty();)
        {
            auto c = p.getAndAdvance();
            if (c == '&')                       r << "&amp;";
            else if (c == '<')                  r << "&lt;";
            else if (c == '>')                  r << "&gt;";
            else if (asciiOnly && c > 126)      r << "&#" << (int) c << ";";
            else                                r << juce::String::charToString (c);
        }
        return utf8 (r);
    }

    std::string jsonEscaped (const juce::String& s)
    {
        auto quoted = juce::JSON::toString (juce::var (s), true);     // with its quotes
        return utf8 (quoted.substring (1, quoted.length() - 1));
    }

    // Walks JSON text without converting it, to find where a value starts and ends
    struct JsonScanner
    {
        std::string_view text;
        size_t pos = 0;

        void skipSpace()
        {
            while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
                ++pos;
        }

        bool skipString()
        {
            if (pos >= text.size() || text[pos] != '"')
                return false;
            for (++pos; pos < text.size(); ++pos)
            {
                if (text[pos] == '\\')
                    ++pos;
                else if (text[pos] == '"')
                {
                    ++pos;
                    return true;
                }
            }
            return false;
        }

        bool skipValue()
        {
            skipSpace();
            if (pos >= text.size())
                return false;
            if (text[pos] == '"')
                return skipString();
            if (text[pos] == '{' || text[pos] == '[')
            {
                int depth = 0;
                while (pos < text.size())
                {
                    auto c = text[pos];
                    if (c == '"')
                    {
                        if (! skipString())
                            return false;
                        continue;
                    }
                    ++pos;
                    if (c == '{' || c == '[')
                        ++depth;
                    else if ((c == '}' || c == ']') && --depth == 0)
                        return true;
                }
                return false;
            }
            while (pos < text.size() && text[pos] != ',' && text[pos] != '}' && text[pos] != ']')
                ++pos;
            return true;
        }

        // At an object: moves to the value of `key`, or stays put and returns false
        bool enter (std::string_view key)
        {
            auto start = pos;
            skipSpace();
            if (pos < text.size() && text[pos] == '{')
            {
                ++pos;
                for (;;)
                {
                    skipSpace();
                    auto keyStart = pos;
                    if (! skipString())
                        break;
                    auto found = text.substr (keyStart + 1, pos - keyStart - 2) == key;
                    skipSpace();
                    if (pos >= text.size() || text[pos++] != ':')
                        break;
                    skipSpace();
                    if (found)
                        return true;
                    if (! skipValue())
                        break;
                    skipSpace();
                    if (pos >= text.size() || text[pos++] != ',')
                        break;
                }
            }
            pos = start;
            return false;
        }
    };

    bool renameInJson (std::string& text, const juce::String& newName)
    {
        size_t start = 0;                       // after the five header lines
        for (int i = 0; i < 5; ++i)
        {
            start = text.find ('\n', start);
            if (start == std::string::npos)
                return false;
            ++start;
        }

        JsonScanner scan { text, start };
        if (! scan.enter ("data"))
            return false;
        scan.enter ("program");                 // track data holds the program one level down
        if (! scan.enter ("name"))
            return false;
        auto from = scan.pos;
        if (! scan.skipString())
            return false;
        text.replace (from + 1, scan.pos - from - 2, jsonEscaped (newName));
        return true;
    }

    bool renameInXml (std::string& text, const juce::String& newName, bool asciiOnly)
    {
        const std::string open = "<ProgramName>", close = "</ProgramName>";
        auto from = text.find (open);
        if (from == std::string::npos)
            return false;
        from += open.size();
        auto to = text.find (close, from);
        if (to == std::string::npos)
            return false;
        text.replace (from, to - from, xmlEscaped (newName, asciiOnly));
        return true;
    }

    // "Kit_[ProgramData]" -> "New_[ProgramData]", as a whole folder name only (not "My Kit_[ProgramData]")
    bool renameFolder (std::string& text, const std::string& from, const std::string& to)
    {
        bool changed = false;
        for (size_t at = 0; (at = text.find (from, at)) != std::string::npos;)
        {
            if (at > 0 && std::string_view ("\"/\\>").find (text[at - 1]) != std::string_view::npos)
            {
                text.replace (at, from.size(), to);
                at += to.size();
                changed = true;
            }
            else
                at += from.size();
        }
        return changed;
    }

    bool renamePgm (juce::MemoryBlock& data, const juce::String& storedName)
    {
        auto* d = static_cast<juce::uint8*> (data.getData());
        auto size = data.getSize();
        size_t at = 0;
        if (size >= 4 && d[0] == 0x07 && d[1] == 0x04)          // MPC2000XL: after the list of sounds
            at = 4 + (size_t) (d[2] | (d[3] << 8)) * 17 + 2;
        else if (size >= 4 && d[0] == 0x07 && d[1] == 0x00)     // MPC3000
            at = 2 + 128 * 17 + 128 * 4;
        if (at == 0 || at + 16 > size)
            return false;
        for (int i = 0; i < 16; ++i)
            d[at + (size_t) i] = (juce::uint8) (i < storedName.length() ? storedName[i] : ' ');
        return true;
    }
}

bool withProgramName (const juce::MemoryBlock& program, bool isPgm, const juce::String& oldStem, const juce::String& newName,
                      bool renameDataFolder, juce::MemoryBlock& out)
{
    auto* bytes = static_cast<const juce::uint8*> (program.getData());
    auto expected = newName;
    bool named = false;
    out = program;

    if (isPgm)
    {
        expected = {};
        for (int i = 0; i < juce::jmin (16, newName.length()); ++i)
            expected << (newName[i] < 127 ? juce::String::charToString (newName[i]) : juce::String ("_"));
        expected = expected.trimEnd();
        named = renamePgm (out, expected);
        if (! named)
            return false;
    }
    else
    {
        auto zipped = program.getSize() >= 2 && bytes[0] == 0x1f && bytes[1] == 0x8b;
        juce::MemoryBlock plain (program);
        if (zipped)
        {
            plain.reset();
            juce::MemoryInputStream raw (program, false);
            juce::GZIPDecompressorInputStream gz (&raw, false, juce::GZIPDecompressorInputStream::gzipFormat);
            gz.readIntoMemoryBlock (plain);
        }

        std::string text (static_cast<const char*> (plain.getData()), plain.getSize());
        named = zipped ? renameInJson (text, newName)
                       : renameInXml (text, newName, ! isValidUtf8 (text.data(), text.size()));
        bool folder = false;
        if (renameDataFolder)
        {
            auto escaped = [zipped] (const juce::String& s) { return (zipped ? jsonEscaped (s) : xmlEscaped (s, false)) + kDataFolder; };
            folder = renameFolder (text, escaped (oldStem), escaped (newName));
        }
        if (! named && ! folder)
            return false;

        out.reset();
        if (zipped)
        {
            juce::MemoryOutputStream result (out, false);
            {
                juce::GZIPCompressorOutputStream gz (result, 9, juce::GZIPCompressorOutputStream::windowBitsGZIP);
                gz.write (text.data(), text.size());
            }
            result.flush();
        }
        else
            out.append (text.data(), text.size());
    }

    // It must still read as the same program, now with this name
    auto parse = [isPgm] (const juce::MemoryBlock& data, Kit& kit)
    {
        juce::StringArray warnings;
        juce::String error;
        return isPgm ? parsePgm (data, kit, warnings, error) : parseXpm (data, kit, warnings, error);
    };
    auto layers = [] (const Kit& kit)
    {
        size_t n = 0;
        for (auto& pad : kit.pads)
            n += pad.layers.size();
        return n;
    };
    Kit before, after;
    return parse (program, before) && parse (out, after)
           && after.name == (named ? expected : before.name)
           && layers (after) == layers (before) && after.pads.size() == before.pads.size();
}

}
