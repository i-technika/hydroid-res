// A shared library that uses hydroid-res, as one of views does, for a program that uses it too
// (app.cpp).
#pragma once

#include <memory>
#include <string>

#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid_res.h"

#if !defined(_WIN32)
#define VIEW_API
#elif defined(consumer_view_EXPORTS)
#define VIEW_API __declspec(dllexport)
#else
#define VIEW_API __declspec(dllimport)
#endif

// hydroid_res_version() of the hydroid-res that the library uses. Another copy of hydroid-res has
// its text at another address.
VIEW_API const char* viewVersion();

// The tables of a .hrt file, made by the library, or null.
VIEW_API std::unique_ptr<hydroid::res::ResourceTable> viewTable(const char* hrt);
VIEW_API hydroid_res_table* viewCTable(const char* hrt);

// helloOf below, called by the library.
VIEW_API std::string viewHello(const hydroid::res::ResourceTable& table);
VIEW_API std::string viewHello(const hydroid_res_table* table);

// string/hello of a table, which both read with code of their own, hence static.
static inline std::string helloOf(const hydroid::res::ResourceTable& table) {
  const auto id = table.find("com.example:string/hello");
  if (!id) return "no string/hello";
  const hydroid::res::Resources resources(table);
  const hydroid::res::Candidate* c = resources.candidate(*id);
  if (c == nullptr) return "no value";
  return std::string(table.package("com.example")->strings.at(c->value.index()));
}

static inline std::string helloOf(const hydroid_res_table* table) {
  const uint32_t id = hydroid_res_table_find(table, "@string/hello", "com.example");
  hydroid_res_resources* resources = hydroid_res_resources_create(table);
  if (resources == nullptr) return "no memory";
  hydroid_res_value value;
  std::string text = "no value";
  if (hydroid_res_resources_value(resources, id, &value, nullptr) == 1 &&
      value.kind == HYDROID_RES_VALUE_STRING) {
    text = value.string;
  }
  hydroid_res_resources_destroy(resources);
  return text;
}
