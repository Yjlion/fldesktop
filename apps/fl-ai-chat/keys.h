// fl-ai-chat: API keys, kept in the keyring (the Secret Service). Without a
// keyring a key is kept until the app is closed, never in a file. A key in
// the environment ($OPENAI_API_KEY and the like) is used when none is saved.
#pragma once
#include <string>

#include "backend.h"

namespace aichat {

bool keyring_available();
// The key for a service ("" for none); the environment's when none is saved
std::string load_key(const BackendConfig &c);
// Saves (or, for "", forgets) a service's key. false: kept for this session only
bool store_key(const std::string &service, const std::string &key, std::string &err);
void forget_key(const std::string &service);
void rename_key(const std::string &from, const std::string &to);

} // namespace aichat
