#ifndef MULTIPART_HPP
#define MULTIPART_HPP

#include <string>
#include <vector>

// One file from a browser form upload (multipart/form-data), e.g. from
// <input type="file" name="file">: its name and its bytes.
struct UploadedFile
{
	// The name the client sent, e.g. "hola.txt", exactly as it came. It can be
	// dangerous ("../../x"), so whoever saves the file must clean it first (B14b).
	std::string filename;

	// The file's bytes. It can contain '\0', so never use it as a char*.
	std::string content;
};

// B14b: true if contentType is multipart/form-data (in any case): the body is a browser form.
bool isMultipart(const std::string& contentType);

// B14a: reads a multipart/form-data body and adds every file in it to files.
// contentType is the value of the request's Content-Type header, which holds the
// separator ("multipart/form-data; boundary=XYZ").
// Text fields and parts with an empty filename (no file chosen) are skipped.
// Returns false if the body isn't a well-formed multipart/form-data body: not
// multipart/form-data, no boundary, a part without its blank line, or no final
// "--XYZ--". Then files is left as it was.
bool parseMultipart(const std::string& contentType, const std::string& body, std::vector<UploadedFile>& files);

#endif
