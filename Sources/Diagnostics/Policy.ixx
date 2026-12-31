/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Catalog;
export import Diagnostics.Source;
export import std.slice;

export namespace luna::diag
{
    struct FeatureProfile
    {
        DiagnosticLanguageRevision revision = DiagnosticLanguageRevision::Cpp29;
        bool defect_reports = true;
        slice<const Text> proposals;

        [[nodiscard]] auto Allows(const Descriptor& d) const noexcept -> bool
        {
            switch (d.status)
            {
                case StandardStatus::Core:
                case StandardStatus::LightExtension:
                    return true;
                case StandardStatus::Cpp26:
                    return static_cast<unsigned>(revision) >= 2026;
                case StandardStatus::Cpp29Draft:
                    return static_cast<unsigned>(revision) >= 2029;
                case StandardStatus::DefectReport:
                    return defect_reports;
                case StandardStatus::Proposal:
                    for (std::size_t i = 0; i < proposals.size(); ++i)
                    {
                        if (EqualText(proposals[i], d.paper)) return true;
                    }
                    return false;
            }
            return false;
        }
    };

    enum class Action : std::uint8_t { Default, Ignore, Warn, Error };

    struct Rule
    {
        ErrorCode code = ErrorCode::Unknown;
        ErrorClass group = ErrorClass::Unknown;
        Action action = Action::Default;
    };

    struct Policy
    {
        bool warnings_enabled = true;
        bool warnings_as_errors = false;
        bool remarks_enabled = true;
        bool notes_enabled = true;
        bool help_enabled = true;
        slice<const Rule> rules;

        [[nodiscard]] auto Resolve(const Descriptor& d, Severity& severity) const noexcept -> bool
        {
            severity = d.severity;
            if (severity == Severity::Help) return help_enabled;
            if (severity == Severity::Note) return notes_enabled;
            if (severity == Severity::Remark) return remarks_enabled;
            if (severity != Severity::Warning) return true;

            Action action = Action::Default;
            for (std::size_t i = 0; i < rules.size(); ++i)
            {
                const auto& rule = rules[i];
                if (rule.action == Action::Default) continue;
                if (rule.code == d.code)
                {
                    action = rule.action;
                    break;
                }
                if (rule.code == ErrorCode::Unknown && rule.group == d.GetErrorClass())
                    action = rule.action;
            }
            if (action == Action::Ignore) return false;
            if (action == Action::Default && !warnings_enabled) return false;
            if (action == Action::Error || (action == Action::Default && warnings_as_errors))
                severity = Severity::Error;
            return true;
        }
    };
} // namespace luna::diag
