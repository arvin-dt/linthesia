// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __STRING_UTIL_H
#define __STRING_UTIL_H
#include <iomanip>

// Handy string macros
#ifndef STRING
#include <sstream>
#define STRING(v) ((static_cast<std::ostringstream&>(std::ostringstream().\
						     flush() << v)).str())
#endif

#include <string>
#include <vector>
#include <locale>
#include <algorithm>
#include <functional>
#include <iostream>

// string_type here can be things like std::string or std::wstring
template<class string_type>
const string_type StringLower(string_type s) {

  std::locale loc;
  
  std::transform(s.begin(), s.end(), s.begin(),
		 std::bind1st( std::mem_fun( &std::ctype<typename string_type::value_type>::tolower ),
			       &std::use_facet< std::ctype<typename string_type::value_type> >( loc ) ) );
  
  return s;
}

// E here is usually wchar_t
template<class E, class T = std::char_traits<E>, class A = std::allocator<E> >
class Widen : public std::unary_function< const std::string&, std::basic_string<E, T, A> > {

public:
  
  Widen(const std::locale& loc = std::locale()) : loc_(loc) {
    pCType_ = &std::use_facet<std::ctype<E> >(loc);
  }

  std::basic_string<E, T, A> operator() (const std::string& str) const {
    if (str.length() == 0) return std::basic_string<E, T, A>();

    typename std::basic_string<E, T, A>::size_type srcLen = str.length();
    const char* pSrcBeg = str.c_str();
    std::vector<E> tmp(srcLen);
    
    pCType_->widen(pSrcBeg, pSrcBeg + srcLen, &tmp[0]);
    return std::basic_string<E, T, A>(&tmp[0], srcLen);
  }

private:

  std::locale loc_;
  const std::ctype<E>* pCType_;
  
  // No copy-constructor or no assignment operator
  Widen(const Widen&);
  Widen& operator= (const Widen&);

};

// Running time as m:ss (or h:mm:ss), rounded to the nearest second
inline std::string FormatDuration(long long microseconds) {
  const long long seconds = (microseconds + 500000) / 1000000;
  const long long minutes = seconds / 60;

  std::ostringstream out;
  out << std::setfill('0');
  if (minutes >= 60)
    out << minutes / 60 << ":" << std::setw(2) << minutes % 60;
  else
    out << minutes;
  out << ":" << std::setw(2) << seconds % 60;
  return out.str();
}

#endif // __STRING_UTIL_H
