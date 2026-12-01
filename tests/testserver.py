#!/usr/bin/env python
from flask import Flask, request, jsonify, Response

app = Flask(__name__)

@app.route('/get', methods=['GET'])
def get_route():
    # Get query parameters
    params = request.args
    # Get headers
    headers = dict(request.headers)
    # Get cookies
    cookies = request.cookies
    # Prepare response
    response_data = {
        'method': 'GET',
        'params': params.to_dict(),
        'headers': headers,
        'cookies': cookies
    }
    return jsonify(response_data), 200

@app.route('/timeout_test', methods=['GET'])
def timeout_test():
    import time
    time.sleep(5)
    return jsonify({'message': 'success'}), 200

@app.route('/stream', methods=['GET'])
def stream_route():
    def generate():
        for i in range(5):
            yield f"chunk-{i}\n"
    return Response(generate(), mimetype='text/plain')

@app.route('/sse', methods=['GET', 'POST'])
def sse_route():
    def generate():
        yield "event: start\nid: 1\nretry: 1500\ndata: hello\n\n"
        yield ": comment\n\n"
        yield "data: line1\rdata: line2\r\n\r\n"
        yield "data: [DONE]\n\n"
    return Response(generate(), mimetype='text/event-stream')

@app.route('/sse_error', methods=['GET'])
def sse_error_route():
    return jsonify({'error': 'bad request'}), 400

@app.route('/idle_stream', methods=['GET'])
def idle_stream_route():
    import time
    chunks = int(request.args.get('chunks', 2))
    delay = float(request.args.get('delay', 2.0))

    def generate():
        for i in range(chunks):
            yield f"chunk-{i}\n"
            if i + 1 < chunks:
                time.sleep(delay)

    return Response(generate(), mimetype='text/plain')

@app.route('/post', methods=['POST'])
def post_route():
    # Handle JSON data
    if request.is_json:
        data = request.get_json()
    else:
        data = request.form.to_dict()
    # Handle files
    files = request.files
    file_data = {}
    for key, file in files.items():
        file_data[key] = file.filename
    # Prepare response
    response_data = {
        'method': 'POST',
        'data': data,
        'files': file_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200


@app.route('/multipart_inspect', methods=['POST', 'PUT', 'PATCH'])
def multipart_inspect_route():
    import hashlib
    from email.parser import BytesParser
    from email.policy import default

    raw_body = request.get_data()
    content_type = request.headers.get('Content-Type', '')
    header_bytes = f'Content-Type: {content_type}\r\nMIME-Version: 1.0\r\n\r\n'.encode('utf-8')
    msg = BytesParser(policy=default).parsebytes(header_bytes + raw_body)

    parts = []
    if msg.is_multipart():
        for part in msg.iter_parts():
            payload = part.get_payload(decode=True) or b''
            filename = part.get_filename()
            entry = {
                'name': part.get_param('name', header='content-disposition'),
                'filename': filename,
                'content_type': part.get_content_type(),
                'size': len(payload),
                'sha256': hashlib.sha256(payload).hexdigest(),
            }
            if filename is None:
                entry['value'] = payload.decode('utf-8', errors='replace')
            parts.append(entry)

    return jsonify({
        'parts': parts,
        'form_lists': {k: v for k, v in request.form.lists()},
    }), 200

@app.route('/put', methods=['PUT'])
def put_route():
    # Handle raw data
    raw_data = request.data.decode('utf-8')
    # Prepare response
    response_data = {
        'method': 'PUT',
        'raw_data': raw_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200

@app.route('/patch', methods=['PATCH'])
def patch_route():
    # Handle form data
    form_data = request.form.to_dict()
    # Prepare response
    response_data = {
        'method': 'PATCH',
        'form_data': form_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200

@app.route('/delete', methods=['DELETE'])
def delete_route():
    # Prepare response
    response_data = {
        'method': 'DELETE',
        'message': 'DELETE request received'
    }
    return jsonify(response_data), 200


@app.route('/multi_cookie', methods=['GET'])
def multi_cookie_route():
    resp = jsonify({'ok': True})
    resp.headers.add('Set-Cookie', 'a=1; Path=/')
    resp.headers.add('Set-Cookie', 'b=2; HttpOnly')
    return resp, 200


@app.route('/redirect_to', methods=['GET', 'POST', 'PUT', 'PATCH'])
def redirect_to_route():
    code = int(request.args.get('code', 302))
    target = request.args.get('target', '/get')
    resp = Response('redirecting', status=code)
    resp.headers['Location'] = target
    return resp


@app.route('/echo_headers', methods=['GET', 'POST'])
def echo_headers_route():
    return jsonify({
        'method': request.method,
        'headers': dict(request.headers),
        'body': request.get_data(as_text=True),
    }), 200


@app.route('/rate_limit', methods=['GET'])
def rate_limit_route():
    resp = jsonify({'error': 'rate_limited'})
    resp.headers['Retry-After'] = '5'
    return resp, 429


@app.route('/v1/embeddings', methods=['POST'])
def openai_embeddings_route():
    auth = request.headers.get('Authorization', '')
    if auth != 'Bearer sk-test-key':
        return jsonify({'error': {'message': 'Unauthorized'}}), 401
    payload = request.get_json()
    return jsonify({
        'object': 'list',
        'model': payload.get('model', ''),
        'data': [{'object': 'embedding', 'index': 0, 'embedding': [0.1, 0.2]}],
    }), 200


@app.route('/v1/chat/completions', methods=['POST'])
def openai_chat_route():
    payload = request.get_json()
    if payload.get('stream'):
        def generate():
            yield 'data: {"id":"1","choices":[{"delta":{"content":"Olá"}}]}\n\n'
            yield 'data: {"id":"1","choices":[{"delta":{"content":" mundo"}}]}\n\n'
            yield 'data: [DONE]\n\n'
        return Response(generate(), mimetype='text/event-stream')
    return jsonify({'id': '1', 'choices': [{'message': {'content': 'Olá mundo'}}]}), 200


@app.route('/v1/files', methods=['POST'])
def openai_files_route():
    purpose = request.form.get('purpose', '')
    uploaded = request.files.get('file')
    data = uploaded.read() if uploaded else b''
    if request.args.get('stream') == '1':
        def generate():
            yield f'data: {{"purpose":"{purpose}","bytes":{len(data)}}}\n\n'
            yield 'data: [DONE]\n\n'
        return Response(generate(), mimetype='text/event-stream')
    return jsonify({
        'id': 'file-123',
        'purpose': purpose,
        'filename': uploaded.filename if uploaded else '',
        'bytes': len(data),
    }), 200

if __name__ == '__main__':
    app.run(debug=True)