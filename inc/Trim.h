#pragma once

#include <string>
#include <regex>
#include <algorithm>
#include <locale>
#include <cctype>
#include <type_traits>

namespace TrimDetail
{
    // std::tolower/toupper are undefined for negative values (e.g. UTF-8 bytes in a signed char)
    template <class C>
    C ToLowerChar(C c)
    {
        if constexpr (std::is_same_v<C, char>)
        {
            return static_cast<C>(std::tolower(static_cast<unsigned char>(c)));
        }
        else
        {
            return static_cast<C>(std::tolower(c));
        }
    }

    template <class C>
    C ToUpperChar(C c)
    {
        if constexpr (std::is_same_v<C, char>)
        {
            return static_cast<C>(std::toupper(static_cast<unsigned char>(c)));
        }
        else
        {
            return static_cast<C>(std::toupper(c));
        }
    }
}

template <class T>
void TrimRight(T& s, const T& trimSet)
{
    typename T::size_type const n = s.find_last_not_of(trimSet);

    if (n != std::string::npos)
    {
        s = s.substr(0, n + 1);
    }
    else
    {
        s.erase();
    }
}

template <class T>
void TrimLeft(T& s, const T& trimSet)
{
    typename T::size_type const n = s.find_first_not_of(trimSet);

    if (n != std::string::npos)
    {
        s = s.substr(n);
    }
    else
    {
        s.erase();
    }
}

template <class T>
void Trim(T& s, const T& trimSet)
{
    TrimRight(s, trimSet);
    TrimLeft(s, trimSet);
}

template <class T>
T CopyToLower(const T& s)
{
    T t(s);
    std::transform(t.begin(), t.end(), t.begin(), [](typename T::value_type c) -> typename T::value_type
        {
            return TrimDetail::ToLowerChar(c);
        });
    return t;
}

template <class T>
T CopyToUpper(const T& s)
{
    T t(s);
    std::transform(t.begin(), t.end(), t.begin(), [](typename T::value_type c) -> typename T::value_type
        {
            return TrimDetail::ToUpperChar(c);
        });
    return t;
}

template <class T>
T ToLower(T&& s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](typename T::value_type c) -> typename T::value_type
        {
            return TrimDetail::ToLowerChar(c);
        });
    return s;
}

template <class T>
T ToUpper(T&& s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](typename T::value_type c) -> typename T::value_type
        {
            return TrimDetail::ToUpperChar(c);
        });
    return s;
}

template<class _Pr>
bool ParseRegEx(const std::string& strToParse, const std::string& strRegExp, _Pr _Pred)
{
    const std::regex e(strRegExp);

    std::sregex_token_iterator i(strToParse.cbegin(), strToParse.cend(), e);
    const std::sregex_token_iterator end;

    if (i != end)
    {
        do
        {
            if (!_Pred(*i))
            {
                break;
            }
        } while (++i != end);

        return true;
    }
    return false;
}